// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

// One participant of an end-to-end benchmark. RunBenchmarks.py starts one process per participant and
// combines their JSON results. Participant 0 drives the measurement, all others are its peers.
//
// Only the public API is used, so that one executable can measure different builds of the SIL Kit library.

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "ProcessMetrics.hpp"

#include "silkit/SilKit.hpp"
#include "silkit/config/all.hpp"
#include "silkit/experimental/participant/ParticipantExtensions.hpp"
#include "silkit/services/all.hpp"
#include "silkit/services/orchestration/all.hpp"

using namespace std::chrono_literals;
using namespace SilKitBenchmarks;

namespace {

using ByteSpan = SilKit::Util::Span<const uint8_t>;

struct Options
{
    std::string scenario{"pingpong"}; // pingpong, stream, steps
    std::string service{"pubsub"};    // pubsub, ethernet, can, rpc
    std::string registryUri{"silkit://localhost:8500"};
    std::string configuration{"{}"};
    std::string output;
    uint32_t index{0};
    uint32_t participants{2};
    size_t size{16};
    double seconds{2.0};
    double warmupSeconds{0.5};
    double rate{0.0};             // stream: messages per second, 0 is as fast as the window allows
    uint32_t messagesPerStep{10}; // steps
    bool touch{true};
};

// --------------------------------------------------------------------------------
//  Payload
// --------------------------------------------------------------------------------

enum class Kind : uint32_t
{
    Probe,
    Warmup,
    Data,
    End,
};

struct Header
{
    int64_t sendTime;
    uint32_t sequence;
    Kind kind;
};

constexpr size_t MinimumSize{sizeof(Header)};

auto Pattern(uint32_t sequence) -> uint8_t
{
    return static_cast<uint8_t>(sequence * 31u + 7u);
}

void FillPayload(std::vector<uint8_t>& buffer, uint32_t sequence, Kind kind, bool touch)
{
    if (touch)
    {
        std::memset(buffer.data() + MinimumSize, Pattern(sequence), buffer.size() - MinimumSize);
    }
    const Header header{MonotonicNow().count(), sequence, kind};
    std::memcpy(buffer.data(), &header, sizeof(header));
}

//! Reads every byte of the payload and verifies it.
auto ReadPayload(ByteSpan data, bool touch) -> Header
{
    Header header{};
    if (data.size() < sizeof(header))
    {
        throw std::runtime_error{"received a truncated payload"};
    }
    std::memcpy(&header, data.data(), sizeof(header));

    if (touch)
    {
        const uint64_t expected = Pattern(header.sequence) * 0x0101010101010101ull;
        uint64_t difference{0};
        size_t offset{sizeof(header)};
        for (; offset + sizeof(uint64_t) <= data.size(); offset += sizeof(uint64_t))
        {
            uint64_t word;
            std::memcpy(&word, data.data() + offset, sizeof(word));
            difference |= word ^ expected;
        }
        for (; offset < data.size(); ++offset)
        {
            difference |= data[offset] ^ Pattern(header.sequence);
        }
        if (difference != 0)
        {
            throw std::runtime_error{"received a corrupted payload"};
        }
    }
    return header;
}

// --------------------------------------------------------------------------------
//  Results
// --------------------------------------------------------------------------------

struct Result
{
    std::map<std::string, double> values;

    void AddLatencies(const std::string& name, std::vector<int64_t>& samples)
    {
        if (samples.empty())
        {
            return;
        }
        std::sort(samples.begin(), samples.end());
        const auto at = [&samples](double quantile) {
            const auto position = quantile * static_cast<double>(samples.size() - 1);
            return static_cast<double>(samples[static_cast<size_t>(position)]) / 1e3;
        };
        values[name + "_p50_us"] = at(0.5);
        values[name + "_p90_us"] = at(0.9);
        values[name + "_p99_us"] = at(0.99);
        values[name + "_p999_us"] = at(0.999);
        values[name + "_max_us"] = at(1.0);
        values[name + "_samples"] = static_cast<double>(samples.size());
    }

    void Write(const Options& options) const
    {
        std::ostringstream json;
        json.precision(12);
        json << "{\"index\": " << options.index;
        for (const auto& value : values)
        {
            json << ", \"" << value.first << "\": " << value.second;
        }
        json << "}\n";

        if (options.output.empty())
        {
            std::cout << json.str();
            return;
        }
        std::ofstream{options.output} << json.str();
    }
};

//! Wall clock and CPU time between Start and Stop.
class Stopwatch
{
public:
    void Start()
    {
        _wall = MonotonicNow();
        _cpu = ProcessCpuTime();
    }

    void Stop()
    {
        _cpu = ProcessCpuTime() - _cpu;
        _wall = MonotonicNow() - _wall;
    }

    auto WallSeconds() const -> double
    {
        return static_cast<double>(_wall.count()) / 1e9;
    }

    void Report(Result& result, double messages) const
    {
        result.values["seconds"] = WallSeconds();
        result.values["cpu_us_per_message"] = static_cast<double>(_cpu.count()) / 1e3 / messages;
        result.values["cpu_load"] = static_cast<double>(_cpu.count()) / static_cast<double>(_wall.count());
        result.values["peak_memory_mib"] = static_cast<double>(PeakMemoryBytes()) / 1024.0 / 1024.0;
    }

private:
    std::chrono::nanoseconds _wall{};
    std::chrono::nanoseconds _cpu{};
};

//! Set once, from any thread. Exceptions raised in handlers are swallowed by SIL Kit, so they are passed on here.
class Completion
{
public:
    void Set()
    {
        {
            std::lock_guard<std::mutex> lock{_mutex};
            _done = true;
        }
        _condition.notify_all();
    }

    void Fail(std::string error)
    {
        {
            std::lock_guard<std::mutex> lock{_mutex};
            _error = std::move(error);
            _done = true;
        }
        _condition.notify_all();
    }

    void Wait(std::chrono::duration<double> timeout)
    {
        std::unique_lock<std::mutex> lock{_mutex};
        if (!_condition.wait_for(lock, timeout, [this] { return _done; }))
        {
            throw std::runtime_error{"timeout while waiting for the measurement to complete"};
        }
        if (!_error.empty())
        {
            throw std::runtime_error{_error};
        }
    }

private:
    std::mutex _mutex;
    std::condition_variable _condition;
    bool _done{false};
    std::string _error;
};

//! Handlers refer to local state of a scenario. Declared after that state, this destroys the participant first.
class ParticipantGuard
{
public:
    explicit ParticipantGuard(std::unique_ptr<SilKit::IParticipant>& participant)
        : _participant{participant}
    {
    }
    ~ParticipantGuard()
    {
        _participant.reset();
    }
    ParticipantGuard(const ParticipantGuard&) = delete;
    ParticipantGuard& operator=(const ParticipantGuard&) = delete;

private:
    std::unique_ptr<SilKit::IParticipant>& _participant;
};

// --------------------------------------------------------------------------------
//  Data channel over one of the services
// --------------------------------------------------------------------------------

using ReceiveFunction = std::function<void(ByteSpan)>;
using SendFunction = std::function<void(const std::vector<uint8_t>&)>;

//! Bus controllers are broadcast media, so they do not separate the directions. PubSub uses topicOut and topicIn.
auto OpenChannel(SilKit::IParticipant& participant, const Options& options, const std::string& topicOut,
                 const std::string& topicIn, ReceiveFunction receive) -> SendFunction
{
    if (options.service == "pubsub")
    {
        auto* publisher = participant.CreateDataPublisher("Out", SilKit::Services::PubSub::PubSubSpec{topicOut, {}}, 0);
        if (receive)
        {
            participant.CreateDataSubscriber(
                "In", SilKit::Services::PubSub::PubSubSpec{topicIn, {}},
                [receive](auto*, const SilKit::Services::PubSub::DataMessageEvent& event) { receive(event.data); });
        }
        return [publisher](const std::vector<uint8_t>& data) { publisher->Publish(data); };
    }
    if (options.service == "ethernet")
    {
        auto* controller = participant.CreateEthernetController("Eth", "EthNet");
        controller->AddFrameHandler([receive](auto*, const SilKit::Services::Ethernet::EthernetFrameEvent& event) {
            receive(event.frame.raw);
        });
        controller->Activate();
        return [controller](const std::vector<uint8_t>& data) {
            controller->SendFrame(SilKit::Services::Ethernet::EthernetFrame{data});
        };
    }
    if (options.service == "can")
    {
        auto* controller = participant.CreateCanController("Can", "CanNet");
        controller->AddFrameHandler([receive](auto*, const SilKit::Services::Can::CanFrameEvent& event) {
            receive(event.frame.dataField);
        });
        controller->SetBaudRate(10'000, 1'000'000, 2'000'000);
        controller->Start();
        return [controller](const std::vector<uint8_t>& data) {
            SilKit::Services::Can::CanFrame frame{};
            frame.canId = 1;
            frame.flags = static_cast<SilKit::Services::Can::CanFrameFlagMask>(
                SilKit::Services::Can::CanFrameFlag::Fdf);
            frame.dlc = static_cast<uint16_t>(data.size());
            frame.dataField = data;
            controller->SendFrame(frame);
        };
    }
    throw std::runtime_error{"unknown service " + options.service};
}

// --------------------------------------------------------------------------------
//  Scenario: ping-pong
// --------------------------------------------------------------------------------

//! Tracks warm-up and measurement of consecutive round trips on the driver.
class RoundTripMeasurement
{
public:
    explicit RoundTripMeasurement(const Options& options)
        : _options{options}
    {
        _samples.reserve(4'000'000);
    }

    //! Record a completed round trip. Returns the kind of the message to send next.
    auto Complete(const Header& header) -> Kind
    {
        const auto now = MonotonicNow();
        if (header.kind == Kind::Probe)
        {
            _warmupStart = now;
            return Kind::Warmup;
        }
        if (header.kind == Kind::Warmup)
        {
            if (now - _warmupStart < std::chrono::duration<double>{_options.warmupSeconds})
            {
                return Kind::Warmup;
            }
            _measurementStart = now;
            _stopwatch.Start();
            return Kind::Data;
        }

        _samples.push_back(now.count() - header.sendTime);
        if (now - _measurementStart < std::chrono::duration<double>{_options.seconds})
        {
            return Kind::Data;
        }
        _stopwatch.Stop();
        return Kind::End;
    }

    auto MakeResult() -> Result
    {
        Result result;
        const auto count = static_cast<double>(_samples.size());
        result.values["roundtrips_per_s"] = count / _stopwatch.WallSeconds();
        _stopwatch.Report(result, count);
        result.AddLatencies("roundtrip", _samples);
        return result;
    }

private:
    const Options& _options;
    std::vector<int64_t> _samples;
    Stopwatch _stopwatch;
    std::chrono::nanoseconds _warmupStart{};
    std::chrono::nanoseconds _measurementStart{};
};

auto TotalTimeout(const Options& options) -> std::chrono::duration<double>
{
    return std::chrono::duration<double>{options.seconds + options.warmupSeconds + 60.0};
}

auto RunPingPong(std::unique_ptr<SilKit::IParticipant>& owner, const Options& options) -> Result
{
    const bool isDriver = options.index == 0;

    RoundTripMeasurement measurement{options};
    Completion completion;
    std::vector<uint8_t> buffer(options.size);
    std::atomic<bool> probed{false};
    uint32_t sequence{0};
    SendFunction send;
    std::mutex sendMutex; // guards send until the channel is open

    auto onReceive = [&](ByteSpan data) {
        try
        {
            const auto header = ReadPayload(data, options.touch);
            std::lock_guard<std::mutex> lock{sendMutex};
            if (!isDriver)
            {
                if (header.kind == Kind::End)
                {
                    completion.Set();
                    return;
                }
                FillPayload(buffer, header.sequence, header.kind, options.touch);
                // echo the time of the driver
                std::memcpy(buffer.data(), &header, sizeof(header));
                send(buffer);
                return;
            }

            if (header.kind == Kind::Probe && probed.exchange(true))
            {
                return; // the answer to a repeated probe
            }
            const auto next = measurement.Complete(header);
            FillPayload(buffer, ++sequence, next, options.touch);
            send(buffer);
            if (next == Kind::End)
            {
                completion.Set();
            }
        }
        catch (const std::exception& error)
        {
            completion.Fail(error.what());
        }
    };

    ParticipantGuard guard{owner};
    auto& participant = *owner;

    {
        std::lock_guard<std::mutex> lock{sendMutex};
        send = OpenChannel(participant, options, isDriver ? "Ping" : "Pong", isDriver ? "Pong" : "Ping", onReceive);
    }

    if (isDriver)
    {
        std::vector<uint8_t> probe(options.size);
        const auto giveUp = MonotonicNow() + 30s;
        while (!probed)
        {
            if (MonotonicNow() > giveUp)
            {
                throw std::runtime_error{"the peer did not answer"};
            }
            FillPayload(probe, 0, Kind::Probe, options.touch);
            send(probe);
            std::this_thread::sleep_for(20ms);
        }
    }

    completion.Wait(TotalTimeout(options));
    if (!isDriver)
    {
        return {};
    }
    std::this_thread::sleep_for(200ms); // let the final message leave
    return measurement.MakeResult();
}

auto RunRpcPingPong(std::unique_ptr<SilKit::IParticipant>& owner, const Options& options) -> Result
{
    using namespace SilKit::Services::Rpc;
    const RpcSpec spec{"Echo", {}};

    Completion completion;
    std::vector<uint8_t> buffer(options.size);
    RoundTripMeasurement measurement{options};
    std::atomic<bool> probed{false};
    uint32_t sequence{0};
    ParticipantGuard guard{owner};
    auto& participant = *owner;

    if (options.index != 0)
    {
        participant.CreateRpcServer("Server", spec, [&](IRpcServer* server, const RpcCallEvent& event) {
            try
            {
                const auto header = ReadPayload(event.argumentData, options.touch);
                FillPayload(buffer, header.sequence, header.kind, options.touch);
                std::memcpy(buffer.data(), &header, sizeof(header));
                server->SubmitResult(event.callHandle, buffer);
                if (header.kind == Kind::End)
                {
                    completion.Set();
                }
            }
            catch (const std::exception& error)
            {
                completion.Fail(error.what());
            }
        });
        completion.Wait(TotalTimeout(options));
        std::this_thread::sleep_for(200ms);
        return {};
    }

    auto* client = participant.CreateRpcClient("Client", spec, [&](IRpcClient* self, const RpcCallResultEvent& event) {
        try
        {
            if (event.callStatus != RpcCallStatus::Success)
            {
                return; // the server is not discovered yet
            }
            const auto header = ReadPayload(event.resultData, options.touch);
            if (header.kind == Kind::End)
            {
                completion.Set();
                return;
            }
            if (header.kind == Kind::Probe && probed.exchange(true))
            {
                return;
            }
            FillPayload(buffer, ++sequence, measurement.Complete(header), options.touch);
            self->Call(buffer);
        }
        catch (const std::exception& error)
        {
            completion.Fail(error.what());
        }
    });

    std::vector<uint8_t> probe(options.size);
    const auto giveUp = MonotonicNow() + 30s;
    while (!probed)
    {
        if (MonotonicNow() > giveUp)
        {
            throw std::runtime_error{"the RPC server did not answer"};
        }
        FillPayload(probe, 0, Kind::Probe, options.touch);
        client->Call(probe);
        std::this_thread::sleep_for(20ms);
    }
    completion.Wait(TotalTimeout(options));
    return measurement.MakeResult();
}

// --------------------------------------------------------------------------------
//  Scenario: stream from the driver to all peers
// --------------------------------------------------------------------------------

struct Acknowledge
{
    uint32_t peer;
    Kind kind;
    uint64_t received;
};

//! SIL Kit queues without bound, so a saturating sender must limit the messages in flight itself.
auto WindowSize(size_t messageSize) -> uint64_t
{
    constexpr size_t maxBytes{8 * 1024 * 1024};
    return std::max<uint64_t>(4, std::min<uint64_t>(1024, maxBytes / messageSize));
}

auto RunStreamDriver(std::unique_ptr<SilKit::IParticipant>& owner, const Options& options) -> Result
{
    const auto peers = options.participants - 1;
    std::mutex mutex;
    std::condition_variable condition;
    std::vector<uint64_t> received(peers, 0);
    std::vector<bool> ready(peers, false);
    std::vector<bool> ended(peers, false);

    ParticipantGuard guard{owner};
    auto& participant = *owner;

    participant.CreateDataSubscriber(
        "Acks", SilKit::Services::PubSub::PubSubSpec{"Acks", {}},
        [&](auto*, const SilKit::Services::PubSub::DataMessageEvent& event) {
        Acknowledge ack{};
        std::memcpy(&ack, event.data.data(), sizeof(ack));
        {
            std::lock_guard<std::mutex> lock{mutex};
            const auto peer = ack.peer - 1;
            ready[peer] = true;
            ended[peer] = ended[peer] || ack.kind == Kind::End;
            received[peer] = std::max(received[peer], ack.received);
        }
        condition.notify_one();
    });
    // Bus controllers deliver to all others only, and peers do not send, hence nothing is received here.
    auto send = OpenChannel(participant, options, "Stream", {}, options.service == "pubsub" ? ReceiveFunction{}
                                                                                          : [](ByteSpan) {});

    std::vector<uint8_t> buffer(options.size);
    const auto all = [](const std::vector<bool>& flags) {
        return std::all_of(flags.begin(), flags.end(), [](bool flag) { return flag; });
    };
    const auto wait = [&](std::unique_lock<std::mutex>& lock, auto predicate) {
        if (!condition.wait_for(lock, 60s, predicate))
        {
            throw std::runtime_error{"timeout while waiting for acknowledges"};
        }
    };

    const auto giveUp = MonotonicNow() + 30s;
    for (bool isReady = false; !isReady;)
    {
        if (MonotonicNow() > giveUp)
        {
            throw std::runtime_error{"not all peers are ready"};
        }
        FillPayload(buffer, 0, Kind::Probe, options.touch);
        send(buffer);
        std::unique_lock<std::mutex> lock{mutex};
        isReady = condition.wait_for(lock, 50ms, [&] { return all(ready); });
    }

    const auto window = WindowSize(options.size);
    const auto interval = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::duration<double>{options.rate > 0.0 ? 1.0 / options.rate : 0.0});

    uint32_t sequence{0};
    uint64_t sent{0};
    const auto sendFor = [&](Kind kind, double seconds) {
        const auto start = MonotonicNow();
        const auto end = start + std::chrono::duration_cast<std::chrono::nanoseconds>(
                                     std::chrono::duration<double>{seconds});
        auto next = start;
        while (MonotonicNow() < end)
        {
            if (options.rate > 0.0)
            {
                // Sleeping is too coarse on Windows, so the CPU load of the sender is meaningless with a rate.
                while (MonotonicNow() < next)
                {
                    std::this_thread::yield();
                }
                next += interval;
            }
            {
                std::unique_lock<std::mutex> lock{mutex};
                wait(lock, [&] { return sent - *std::min_element(received.begin(), received.end()) < window; });
            }
            FillPayload(buffer, ++sequence, kind, options.touch);
            send(buffer);
            ++sent;
        }
    };

    sendFor(Kind::Warmup, options.warmupSeconds);
    const auto sentInWarmup = sent;
    Stopwatch stopwatch;
    stopwatch.Start();
    sendFor(Kind::Data, options.seconds);
    const auto messages = static_cast<double>(sent - sentInWarmup);
    FillPayload(buffer, ++sequence, Kind::End, options.touch);
    send(buffer);
    {
        std::unique_lock<std::mutex> lock{mutex};
        wait(lock, [&] { return all(ended); });
    }
    stopwatch.Stop();

    Result result;
    result.values["messages_per_s"] = messages / stopwatch.WallSeconds();
    // delivered bytes, summed over all receivers
    result.values["throughput_mib_per_s"] =
        messages * static_cast<double>(options.size) * peers / 1024.0 / 1024.0 / stopwatch.WallSeconds();
    stopwatch.Report(result, messages);
    return result;
}

auto RunStreamPeer(std::unique_ptr<SilKit::IParticipant>& owner, const Options& options) -> Result
{
    SilKit::Services::PubSub::IDataPublisher* acks{nullptr};
    const auto acknowledgeEvery = std::max<uint64_t>(1, WindowSize(options.size) / 4);
    Completion completion;
    Stopwatch stopwatch;
    std::vector<int64_t> latencies;
    latencies.reserve(4'000'000);
    uint64_t received{0};

    const auto acknowledge = [&](Kind kind) {
        const Acknowledge ack{options.index, kind, received};
        acks->Publish(ByteSpan{reinterpret_cast<const uint8_t*>(&ack), sizeof(ack)});
    };

    ParticipantGuard guard{owner};
    auto& participant = *owner;

    acks = participant.CreateDataPublisher("Acks", SilKit::Services::PubSub::PubSubSpec{"Acks", {}}, 0);
    OpenChannel(participant, options, "Unused", "Stream", [&](ByteSpan data) {
        try
        {
            const auto header = ReadPayload(data, options.touch);
            if (header.kind == Kind::Probe)
            {
                acknowledge(Kind::Probe);
                return;
            }
            if (header.kind == Kind::End)
            {
                stopwatch.Stop();
                acknowledge(Kind::End);
                completion.Set();
                return;
            }
            if (header.kind == Kind::Data)
            {
                if (latencies.empty())
                {
                    stopwatch.Start();
                }
                latencies.push_back(MonotonicNow().count() - header.sendTime);
            }
            if (++received % acknowledgeEvery == 0)
            {
                acknowledge(header.kind);
            }
        }
        catch (const std::exception& error)
        {
            completion.Fail(error.what());
        }
    });

    completion.Wait(TotalTimeout(options));
    std::this_thread::sleep_for(200ms); // let the final acknowledge leave

    Result result;
    stopwatch.Report(result, static_cast<double>(latencies.size()));
    result.AddLatencies("latency", latencies);
    return result;
}

// --------------------------------------------------------------------------------
//  Scenario: time-stepped simulation, everyone sends to everyone
// --------------------------------------------------------------------------------

auto RunSteps(std::unique_ptr<SilKit::IParticipant>& owner, const Options& options) -> Result
{
    using namespace SilKit::Services::Orchestration;

    const auto nameOf = [](uint32_t index) { return "Participant" + std::to_string(index); };

    Completion completion;
    std::atomic<uint64_t> received{0};
    std::vector<uint8_t> buffer(options.size);
    uint32_t sequence{0};
    uint64_t steps{0};
    uint64_t receivedAtStart{0};
    uint64_t receivedAtStop{0};
    Stopwatch stopwatch;
    std::chrono::nanoseconds start{};
    bool isMeasuring{false};
    bool isStopped{false};
    ParticipantGuard guard{owner};
    auto& participant = *owner;

    auto* publisher = participant.CreateDataPublisher("Out", SilKit::Services::PubSub::PubSubSpec{"Steps", {}}, 0);
    participant.CreateDataSubscriber("In", SilKit::Services::PubSub::PubSubSpec{"Steps", {}},
                                     [&](auto*, const SilKit::Services::PubSub::DataMessageEvent& event) {
        try
        {
            ReadPayload(event.data, options.touch);
            ++received;
        }
        catch (const std::exception& error)
        {
            completion.Fail(error.what());
        }
    });

    auto* lifecycle = participant.CreateLifecycleService({OperationMode::Coordinated});
    auto* timeSync = lifecycle->CreateTimeSyncService();

    if (options.index == 0)
    {
        std::vector<std::string> required;
        for (uint32_t index = 0; index < options.participants; ++index)
        {
            required.push_back(nameOf(index));
        }
        SilKit::Experimental::Participant::CreateSystemController(&participant)->SetWorkflowConfiguration({required});
    }

    timeSync->SetSimulationStepHandler([&](std::chrono::nanoseconds, std::chrono::nanoseconds) {
        if (isStopped)
        {
            return;
        }
        const auto now = MonotonicNow();
        if (start == 0ns)
        {
            start = now;
        }
        if (!isMeasuring && now - start >= std::chrono::duration<double>{options.warmupSeconds})
        {
            isMeasuring = true;
            receivedAtStart = received;
            stopwatch.Start();
        }
        else if (isMeasuring)
        {
            ++steps;
            if (now - start >= std::chrono::duration<double>{options.warmupSeconds + options.seconds})
            {
                isStopped = true;
                receivedAtStop = received;
                stopwatch.Stop();
                if (options.index == 0)
                {
                    lifecycle->Stop("measurement complete");
                }
                return;
            }
        }
        for (uint32_t i = 0; i < options.messagesPerStep; ++i)
        {
            FillPayload(buffer, ++sequence, Kind::Data, options.touch);
            publisher->Publish(buffer);
        }
    }, 1ms);

    auto finalState = lifecycle->StartLifecycle();
    if (finalState.wait_for(TotalTimeout(options)) != std::future_status::ready)
    {
        throw std::runtime_error{"timeout while waiting for the simulation to stop"};
    }
    if (!isStopped)
    {
        // The driver stopped first. All participants advance in lockstep, so the measured interval is still valid.
        isStopped = true;
        receivedAtStop = received;
        stopwatch.Stop();
    }
    completion.Set();
    completion.Wait(1s); // report failures of the receive handler

    Result result;
    const auto delivered = static_cast<double>(receivedAtStop - receivedAtStart);
    result.values["steps_per_s"] = static_cast<double>(steps) / stopwatch.WallSeconds();
    result.values["received_mib_per_s"] =
        delivered * static_cast<double>(options.size) / 1024.0 / 1024.0 / stopwatch.WallSeconds();
    stopwatch.Report(result, std::max(1.0, delivered));
    return result;
}

// --------------------------------------------------------------------------------
//  Command line
// --------------------------------------------------------------------------------

auto ParseOptions(int argc, char** argv) -> Options
{
    Options options;
    for (int i = 1; i < argc; ++i)
    {
        const std::string name{argv[i]};
        if (name == "--no-touch")
        {
            options.touch = false;
            continue;
        }
        if (i + 1 >= argc)
        {
            throw std::runtime_error{"missing value for " + name};
        }
        const std::string value{argv[++i]};
        if (name == "--scenario")
            options.scenario = value;
        else if (name == "--service")
            options.service = value;
        else if (name == "--registry-uri")
            options.registryUri = value;
        else if (name == "--configuration")
            options.configuration = value;
        else if (name == "--output")
            options.output = value;
        else if (name == "--index")
            options.index = static_cast<uint32_t>(std::stoul(value));
        else if (name == "--participants")
            options.participants = static_cast<uint32_t>(std::stoul(value));
        else if (name == "--size")
            options.size = std::stoul(value);
        else if (name == "--seconds")
            options.seconds = std::stod(value);
        else if (name == "--warmup-seconds")
            options.warmupSeconds = std::stod(value);
        else if (name == "--rate")
            options.rate = std::stod(value);
        else if (name == "--messages-per-step")
            options.messagesPerStep = static_cast<uint32_t>(std::stoul(value));
        else
            throw std::runtime_error{"unknown option " + name};
    }
    if (options.size < MinimumSize)
    {
        throw std::runtime_error{"the message size must be at least " + std::to_string(MinimumSize)};
    }
    if (options.participants < 2 || options.index >= options.participants)
    {
        throw std::runtime_error{"at least two participants are required, and the index must be one of them"};
    }
    return options;
}

auto Run(std::unique_ptr<SilKit::IParticipant>& participant, const Options& options) -> Result
{
    if (options.scenario == "pingpong")
    {
        return options.service == "rpc" ? RunRpcPingPong(participant, options) : RunPingPong(participant, options);
    }
    if (options.scenario == "stream")
    {
        return options.index == 0 ? RunStreamDriver(participant, options) : RunStreamPeer(participant, options);
    }
    if (options.scenario == "steps")
    {
        return RunSteps(participant, options);
    }
    throw std::runtime_error{"unknown scenario " + options.scenario};
}

} // namespace

int main(int argc, char** argv)
{
    try
    {
        const auto options = ParseOptions(argc, argv);
        auto participant = SilKit::CreateParticipant(
            SilKit::Config::ParticipantConfigurationFromString(options.configuration),
            "Participant" + std::to_string(options.index), options.registryUri);

        Run(participant, options).Write(options);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "error: " << error.what() << std::endl;
        return 1;
    }
}
