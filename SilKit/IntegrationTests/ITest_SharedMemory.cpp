// SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "gtest/gtest.h"

#include "silkit/SilKit.hpp"
#include "silkit/experimental/participant/ParticipantExtensions.hpp"
#include "silkit/services/orchestration/all.hpp"
#include "silkit/services/pubsub/all.hpp"
#include "silkit/services/rpc/all.hpp"
#include "silkit/vendor/CreateSilKitRegistry.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#else
#include <fstream>
#include <sstream>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace std::chrono_literals;

using SilKit::Services::PubSub::DataMessageEvent;
using SilKit::Services::PubSub::IDataPublisher;
using SilKit::Services::PubSub::IDataSubscriber;
using SilKit::Services::PubSub::PubSubSpec;

const std::string Off{R"({"Middleware": {"SharedMemory": {"Enabled": false}}})"};
const std::string On{R"({"Middleware": {"SharedMemory": {"Enabled": true}}})"};
const std::string OnWithTcp{R"({"Middleware": {"EnableDomainSockets": false, "SharedMemory": {"Enabled": true}}})"};
const std::string OnWithSpinning{R"({"Middleware": {"SharedMemory": {"Enabled": true, "SpinMicroseconds": 100}}})"};
const std::string OnWithSmallPool{R"({"Middleware": {"SharedMemory": {"Enabled": true, "MaxPoolSizeMiB": 1}}})"};
const std::string OnWithoutPool{R"({"Middleware": {"SharedMemory": {"Enabled": true, "MaxPoolSizeMiB": 0}}})"};

//! \brief A message that can be checked completely: its number, followed by bytes that depend on it.
void Fill(uint8_t* bytes, size_t size, uint32_t number)
{
    std::memset(bytes, static_cast<int>(number * 31 + 7) & 0xff, size);
    std::memcpy(bytes, &number, sizeof(number));
}

auto IsIntact(SilKit::Util::Span<const uint8_t> bytes, uint32_t number) -> bool
{
    std::vector<uint8_t> expected(bytes.size());
    Fill(expected.data(), expected.size(), number);
    return std::equal(bytes.begin(), bytes.end(), expected.begin());
}


//! \brief Whether the bytes are in memory that is mapped by several processes, and not on the heap.
auto IsInSharedMemory(const uint8_t* bytes) -> bool
{
#ifdef _WIN32
    MEMORY_BASIC_INFORMATION information{};
    return VirtualQuery(bytes, &information, sizeof(information)) != 0 && information.Type == MEM_MAPPED;
#elif defined(__APPLE__)
    auto address = reinterpret_cast<vm_address_t>(bytes);
    vm_size_t size{0};
    vm_region_basic_info_data_64_t information{};
    mach_msg_type_number_t count{VM_REGION_BASIC_INFO_COUNT_64};
    mach_port_t object{MACH_PORT_NULL};
    const auto result = vm_region_64(mach_task_self(), &address, &size, VM_REGION_BASIC_INFO_64,
                                     reinterpret_cast<vm_region_info_t>(&information), &count, &object);
    // NB: finds the next region if there is none at this address
    return result == KERN_SUCCESS && address <= reinterpret_cast<vm_address_t>(bytes)
           && information.inheritance == VM_INHERIT_SHARE;
#else
    std::ifstream maps{"/proc/self/maps"};
    const auto address = reinterpret_cast<uintptr_t>(bytes);
    for (std::string line; std::getline(maps, line);)
    {
        std::istringstream stream{line};
        uintptr_t begin{0};
        uintptr_t end{0};
        char dash{0};
        std::string permissions;
        stream >> std::hex >> begin >> dash >> end >> permissions;
        if (begin <= address && address < end)
        {
            return permissions.size() == 4 && permissions[3] == 's';
        }
    }
    return false;
#endif
}

struct Message
{
    std::vector<uint8_t> bytes;
    bool isShared;
};

class Inbox
{
public:
    void Subscribe(SilKit::IParticipant* participant, std::chrono::microseconds handlerDuration = 0us,
                   const std::string& topic = "Topic")
    {
        participant->CreateDataSubscriber("Subscriber", PubSubSpec{topic, {}},
                                          [this, handlerDuration](IDataSubscriber*, const DataMessageEvent& event) {
            const auto isShared = event.data.size() >= 1024 && IsInSharedMemory(event.data.data());
            if (handlerDuration > 0us)
            {
                std::this_thread::sleep_for(handlerDuration);
            }
            std::lock_guard<std::mutex> lock{_mutex};
            _messages.push_back({SilKit::Util::ToStdVector(event.data), isShared});
            _changed.notify_all();
        });
    }

    auto WaitFor(size_t count) -> std::vector<Message>
    {
        std::unique_lock<std::mutex> lock{_mutex};
        EXPECT_TRUE(_changed.wait_for(lock, 20s, [&] { return _messages.size() >= count; }))
            << "received " << _messages.size() << " of " << count;
        return _messages;
    }

    void Clear()
    {
        std::lock_guard<std::mutex> lock{_mutex};
        _messages.clear();
    }

private:
    std::mutex _mutex;
    std::condition_variable _changed;
    std::vector<Message> _messages;
};

class ITest_SharedMemory : public testing::Test
{
protected:
    ITest_SharedMemory()
        : _registry{SilKit::Vendor::Vector::CreateSilKitRegistry(
              SilKit::Config::ParticipantConfigurationFromString(""))}
        , _registryUri{_registry->StartListening("silkit://127.0.0.1:0")}
    {
    }

    auto Join(const std::string& name, const std::string& configuration) -> std::unique_ptr<SilKit::IParticipant>
    {
        return SilKit::CreateParticipant(SilKit::Config::ParticipantConfigurationFromString(configuration), name,
                                         _registryUri);
    }

    //! The history delivers the message even if the subscriber is not yet known when it is published.
    static auto CreatePublisher(SilKit::IParticipant* participant) -> IDataPublisher*
    {
        return participant->CreateDataPublisher("Publisher", PubSubSpec{"Topic", {}}, 1);
    }

    static void Publish(IDataPublisher* publisher, size_t size, uint32_t number)
    {
        std::vector<uint8_t> bytes(size);
        Fill(bytes.data(), size, number);
        publisher->Publish(bytes);
    }

    //! Publish until the receiver reads the memory of the sender, and not a copy of it.
    static auto BecomesShared(IDataPublisher* publisher, Inbox& inbox) -> bool
    {
        auto isShared = false;
        for (int attempt = 0; attempt < 50 && !isShared; ++attempt)
        {
            inbox.Clear();
            Publish(publisher, 100'000, 1);
            isShared = inbox.WaitFor(1).at(0).isShared;
            std::this_thread::sleep_for(isShared ? 0ms : 10ms);
        }
        inbox.Clear();
        return isShared;
    }

    //! All sizes, in particular around the limits where messages are sent in a different way.
    static void ExpectAllSizesInOrder(IDataPublisher* publisher, Inbox& inbox)
    {
        const std::vector<size_t> sizes{4,         100,    1023,    1024,        4000,           16'000,
                                        16 * 1024, 16'500, 100'000, 1024 * 1024, 3 * 1024 * 1024};
        std::vector<size_t> expectedSizes;
        uint32_t number{0};
        for (int round = 0; round < 20; ++round)
        {
            for (size_t i = 0; i < sizes.size(); ++i)
            {
                const auto size = sizes[(i * 7 + static_cast<size_t>(round)) % sizes.size()];
                Publish(publisher, size, number);
                expectedSizes.push_back(size);
                ++number;
            }
        }

        const auto received = inbox.WaitFor(expectedSizes.size());
        ASSERT_EQ(received.size(), expectedSizes.size());
        for (uint32_t i = 0; i < received.size(); ++i)
        {
            ASSERT_EQ(received[i].bytes.size(), expectedSizes[i]) << i;
            ASSERT_TRUE(IsIntact(received[i].bytes, i)) << i;
        }
    }

    void ExpectMessagesInOrderBetween(const std::string& senderConfiguration, const std::string& receiverConfiguration,
                                      bool isShared)
    {
        // both directions, because the connection is set up by the one that joins last
        for (const auto senderJoinsFirst : {true, false})
        {
            // NB: before the participants, which may call the handlers until they are destroyed
            Inbox inbox;
            std::unique_ptr<SilKit::IParticipant> sender;
            std::unique_ptr<SilKit::IParticipant> receiver;
            if (senderJoinsFirst)
            {
                sender = Join("Sender", senderConfiguration);
            }
            receiver = Join("Receiver", receiverConfiguration);
            if (!senderJoinsFirst)
            {
                sender = Join("Sender", senderConfiguration);
            }

            inbox.Subscribe(receiver.get());
            auto* publisher = CreatePublisher(sender.get());
            EXPECT_EQ(BecomesShared(publisher, inbox), isShared);

            ExpectAllSizesInOrder(publisher, inbox);
        }
    }

    std::unique_ptr<SilKit::Vendor::Vector::ISilKitRegistry> _registry;
    std::string _registryUri;
};

TEST_F(ITest_SharedMemory, all_messages_arrive_in_order_both_on)
{
    ExpectMessagesInOrderBetween(On, On, true);
}

TEST_F(ITest_SharedMemory, all_messages_arrive_in_order_over_tcp)
{
    ExpectMessagesInOrderBetween(OnWithTcp, OnWithTcp, true);
}

TEST_F(ITest_SharedMemory, all_messages_arrive_in_order_with_spinning)
{
    ExpectMessagesInOrderBetween(OnWithSpinning, OnWithSpinning, true);
}

TEST_F(ITest_SharedMemory, all_messages_arrive_in_order_with_small_pool)
{
    ExpectMessagesInOrderBetween(OnWithSmallPool, On, true);
}

TEST_F(ITest_SharedMemory, all_messages_arrive_in_order_without_pool)
{
    ExpectMessagesInOrderBetween(OnWithoutPool, On, false);
}

TEST_F(ITest_SharedMemory, all_messages_arrive_in_order_only_sender_on)
{
    ExpectMessagesInOrderBetween(On, Off, false);
}

TEST_F(ITest_SharedMemory, all_messages_arrive_in_order_only_receiver_on)
{
    ExpectMessagesInOrderBetween(Off, On, false);
}

TEST_F(ITest_SharedMemory, first_messages_are_in_order_while_the_connection_switches)
{
    // The history of the publisher and the first messages may be sent at any moment of the switch.
    for (int round = 0; round < 20; ++round)
    {
        auto sender = Join("Sender", On);
        auto* publisher = CreatePublisher(sender.get());

        std::atomic<bool> stop{false};
        std::thread publishing{[&] {
            for (uint32_t number = 0; !stop; ++number)
            {
                Publish(publisher, number % 3 == 0 ? 50'000 : 50, number);
                if (number % 10 == 0)
                {
                    std::this_thread::yield();
                }
            }
        }};

        Inbox inbox;
        auto receiver = Join("Receiver", On);
        inbox.Subscribe(receiver.get());
        const auto received = inbox.WaitFor(200);
        stop = true;
        publishing.join();

        uint32_t first{0};
        std::memcpy(&first, received.at(0).bytes.data(), sizeof(first));
        // NB: the message from the history may precede messages that were not sent to this subscriber
        uint32_t second{0};
        std::memcpy(&second, received.at(1).bytes.data(), sizeof(second));
        ASSERT_LT(first, second);
        for (uint32_t i = 1; i < received.size(); ++i)
        {
            ASSERT_TRUE(IsIntact(received[i].bytes, second + i - 1)) << "round " << round << " message " << i;
        }
        receiver.reset();
    }
}

TEST_F(ITest_SharedMemory, answers_and_bursts_stay_in_order)
{
    // Single messages that are answered take a different path than bursts, change between them all the time.
    for (const auto& configuration : {On, OnWithSpinning})
    {
        // NB: before the participants, which may call the handlers until they are destroyed
        std::atomic<uint32_t> errors{0};
        Inbox inbox;
        auto pinging = Join("Pinging", configuration);
        auto echoing = Join("Echoing", configuration);

        auto* echo = echoing->CreateDataPublisher("Publisher", PubSubSpec{"Echo", {}}, 1);
        echoing->CreateDataSubscriber("Subscriber", PubSubSpec{"Topic", {}},
                                      [&, expected = 0u](IDataSubscriber*, const DataMessageEvent& event) mutable {
            errors += IsIntact(event.data, expected++) ? 0 : 1;
            echo->Publish(event.data);
        });

        inbox.Subscribe(pinging.get(), 0us, "Echo");
        auto* publisher = CreatePublisher(pinging.get());

        const std::vector<size_t> sizes{16, 16, 1500, 16, 3000, 16, 50'000};
        uint32_t number{0};
        for (uint32_t round = 0; round < 3000; ++round)
        {
            const auto count = round % 20 < 15 ? 1u : round % 20 - 13;
            const auto first = number;
            for (uint32_t i = 0; i < count; ++i, ++number)
            {
                Publish(publisher, sizes[number % sizes.size()], number);
            }

            const auto answers = inbox.WaitFor(count);
            ASSERT_EQ(answers.size(), count) << "round " << round;
            for (uint32_t i = 0; i < count; ++i)
            {
                ASSERT_TRUE(IsIntact(answers[i].bytes, first + i)) << "round " << round << " message " << i;
            }
            inbox.Clear();
        }
        EXPECT_EQ(errors, 0u);
    }
}

TEST_F(ITest_SharedMemory, slow_receiver_gets_all_messages)
{
    Inbox inbox;
    auto sender = Join("Sender", OnWithSmallPool);
    auto receiver = Join("Receiver", On);
    inbox.Subscribe(receiver.get(), 1ms);
    auto* publisher = CreatePublisher(sender.get());
    ASSERT_TRUE(BecomesShared(publisher, inbox));

    // 20 times as much as fits into the pool, and faster than the receiver returns the memory
    constexpr uint32_t count = 200;
    for (uint32_t i = 0; i < count; ++i)
    {
        Publish(publisher, 100'000, i);
    }

    const auto received = inbox.WaitFor(count);
    for (uint32_t i = 0; i < count; ++i)
    {
        ASSERT_TRUE(IsIntact(received[i].bytes, i)) << i;
    }
}

TEST_F(ITest_SharedMemory, last_messages_of_a_leaving_participant_arrive)
{
    Inbox inbox;
    auto receiver = Join("Receiver", On);
    inbox.Subscribe(receiver.get());

    for (int round = 0; round < 20; ++round)
    {
        std::promise<void> answered;
        auto sender = Join("Sender", On);
        // The answer confirms that everything before it is in the ring. The messages are small and few enough to fit into it:
        // what still waits for the socket or for space is lost when a participant leaves, with and without shared memory.
        sender->CreateDataSubscriber("Confirmation", PubSubSpec{"Topic", {}},
                                     [&, done = false](IDataSubscriber*, const DataMessageEvent& event) mutable {
            if (event.data.size() == 5 && !done)
            {
                done = true;
                answered.set_value();
            }
        });
        auto* publisher = CreatePublisher(sender.get());
        ASSERT_TRUE(BecomesShared(publisher, inbox));
        for (uint32_t i = 0; i < 100; ++i)
        {
            Publish(publisher, 500, i);
        }
        publisher->Publish(std::vector<uint8_t>(5));
        ASSERT_EQ(answered.get_future().wait_for(20s), std::future_status::ready);
        sender.reset();

        inbox.WaitFor(101);
        inbox.Clear();
    }
}

TEST_F(ITest_SharedMemory, participants_can_join_and_leave_during_traffic)
{
    std::atomic<uint32_t> receivedByPermanent{0};
    std::atomic<uint32_t> errors{0};
    auto sender = Join("Sender", OnWithSpinning);
    auto* publisher = CreatePublisher(sender.get());
    auto permanent = Join("Permanent", On);
    permanent->CreateDataSubscriber("Subscriber", PubSubSpec{"Topic", {}},
                                    [&](IDataSubscriber*, const DataMessageEvent& event) {
        uint32_t number{0};
        std::memcpy(&number, event.data.data(), sizeof(number));
        if (!IsIntact(event.data, number))
        {
            ++errors;
        }
        ++receivedByPermanent;
    });

    std::atomic<bool> stop{false};
    std::atomic<uint32_t> sent{0};
    std::thread publishing{[&] {
        while (!stop)
        {
            if (sent - receivedByPermanent > 100 && receivedByPermanent > 0)
            {
                std::this_thread::yield();
                continue;
            }
            const auto number = sent.load();
            Publish(publisher, 20'000 + (number % 5) * 10'000, number);
            ++sent;
        }
    }};

    for (int round = 0; round < 15; ++round)
    {
        Inbox inbox;
        auto temporary = Join("Temporary", round % 3 == 0 ? Off : On);
        inbox.Subscribe(temporary.get());
        for (const auto& payload : inbox.WaitFor(50))
        {
            uint32_t number{0};
            std::memcpy(&number, payload.bytes.data(), sizeof(number));
            ASSERT_TRUE(IsIntact(payload.bytes, number));
        }
        temporary.reset();
    }
    stop = true;
    publishing.join();
    EXPECT_EQ(errors, 0u);
}

TEST_F(ITest_SharedMemory, data_arrives_before_the_next_simulation_step)
{
    using namespace SilKit::Services::Orchestration;
    static constexpr uint32_t messagesPerStep = 5;
    static constexpr auto lastStep = 300ms;

    auto controller = Join("Controller", On);
    SilKit::Experimental::Participant::CreateSystemController(controller.get())
        ->SetWorkflowConfiguration({{"A", "B", "C"}});

    struct Simulated
    {
        std::unique_ptr<SilKit::IParticipant> participant;
        ITimeSyncService* timeSync{nullptr};
        ILifecycleService* lifecycle{nullptr};
        IDataPublisher* publisher{nullptr};
        std::map<uint32_t, uint32_t> nextNumber;
        uint32_t index{0};
        uint32_t steps{0};
        std::vector<std::string> errors;
        std::future<ParticipantState> finalState;
    };
    // the pool of B is too small, so that a part of its messages is sent through the socket
    std::vector<std::pair<std::string, std::string>> names{{"A", On}, {"B", OnWithSmallPool}, {"C", OnWithSpinning}};
    std::vector<std::unique_ptr<Simulated>> all;
    for (const auto& [name, configuration] : names)
    {
        auto simulated = std::make_unique<Simulated>();
        auto* self = simulated.get();
        self->index = static_cast<uint32_t>(all.size());
        self->participant = Join(name, configuration);
        self->lifecycle = self->participant->CreateLifecycleService({OperationMode::Coordinated});
        self->timeSync = self->lifecycle->CreateTimeSyncService();
        self->publisher = self->participant->CreateDataPublisher("Publisher", PubSubSpec{"Topic", {}});
        self->participant->CreateDataSubscriber("Subscriber", PubSubSpec{"Topic", {}},
                                                [self](IDataSubscriber*, const DataMessageEvent& event) {
            uint32_t header[2];
            std::memcpy(header, event.data.data(), sizeof(header));
            // NB: messages before the subscription became active are not received
            const auto next = self->nextNumber.find(header[0]);
            if (next != self->nextNumber.end() && next->second != header[1])
            {
                self->errors.push_back("sender " + std::to_string(header[0]) + ": expected "
                                       + std::to_string(next->second) + ", got " + std::to_string(header[1]));
            }
            self->nextNumber[header[0]] = header[1] + 1;
        });
        self->timeSync->SetSimulationStepHandler([self](auto now, auto) {
            // the others have finished all previous steps, so their messages must be here
            for (const auto& [sender, next] : self->nextNumber)
            {
                if (sender != self->index && next < self->steps * messagesPerStep)
                {
                    self->errors.push_back("step " + std::to_string(self->steps) + ": sender " + std::to_string(sender)
                                           + " is only at " + std::to_string(next));
                }
            }
            for (uint32_t i = 0; i < messagesPerStep; ++i)
            {
                std::vector<uint8_t> bytes(i % 2 == 0 ? 10 : 400'000);
                const uint32_t header[2]{self->index, self->steps * messagesPerStep + i};
                std::memcpy(bytes.data(), header, sizeof(header));
                self->publisher->Publish(bytes);
            }
            ++self->steps;
            if (now == lastStep)
            {
                self->lifecycle->Stop("done");
            }
        }, 1ms);
        all.push_back(std::move(simulated));
    }
    for (auto& simulated : all)
    {
        simulated->finalState = simulated->lifecycle->StartLifecycle();
    }
    for (auto& simulated : all)
    {
        ASSERT_EQ(simulated->finalState.wait_for(60s), std::future_status::ready);
        EXPECT_GE(simulated->steps, 299u);
        EXPECT_EQ(simulated->nextNumber.size(), 3u);
        EXPECT_TRUE(simulated->errors.empty())
            << simulated->errors.size() << " errors, first: " << simulated->errors.front();
    }
}

TEST_F(ITest_SharedMemory, rpc_works_in_both_directions)
{
    using namespace SilKit::Services::Rpc;
    std::mutex mutex;
    std::condition_variable changed;
    uint32_t answers{0};
    uint32_t unavailable{0};
    uint32_t errors{0};
    size_t expectedSize{0};

    auto clientParticipant = Join("Client", On);
    auto serverParticipant = Join("Server", On);
    serverParticipant->CreateRpcServer("Server", RpcSpec{"Function", {}},
                                       [](IRpcServer* server, const RpcCallEvent& event) {
        const auto size = event.argumentData.size();
        uint32_t number{0};
        std::memcpy(&number, event.argumentData.data(), sizeof(number));
        std::vector<uint8_t> result(IsIntact(event.argumentData, number) ? size : 4);
        Fill(result.data(), result.size(), number + 1);
        server->SubmitResult(event.callHandle, result);
    });

    auto* client = clientParticipant->CreateRpcClient("Client", RpcSpec{"Function", {}},
                                                      [&](IRpcClient*, const RpcCallResultEvent& event) {
        std::lock_guard<std::mutex> lock{mutex};
        if (event.callStatus != RpcCallStatus::Success)
        {
            ++unavailable;
        }
        else
        {
            if (event.resultData.size() != expectedSize || !IsIntact(event.resultData, answers + 1))
            {
                ++errors;
            }
            ++answers;
        }
        changed.notify_all();
    });

    for (uint32_t i = 0; i < 300;)
    {
        std::unique_lock<std::mutex> lock{mutex};
        expectedSize = i % 2 == 0 ? 100 : 100'000;
        std::vector<uint8_t> argument(expectedSize);
        Fill(argument.data(), argument.size(), i);
        const auto unavailableBefore = unavailable;
        lock.unlock();
        client->Call(argument);
        lock.lock();
        ASSERT_TRUE(changed.wait_for(lock, 20s, [&] { return answers == i + 1 || unavailable > unavailableBefore; }));
        if (answers == i + 1)
        {
            ++i;
        }
        else
        {
            // the server was not found yet
            lock.unlock();
            std::this_thread::sleep_for(10ms);
        }
    }
    EXPECT_EQ(errors, 0u);
}

} // namespace
