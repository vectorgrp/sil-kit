// SPDX-FileCopyrightText: 2024 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "ApplicationBase.hpp"
#include "FlexrayDemoCommon.hpp"

using namespace SilKit::Services::Flexray;

class FlexrayNode0 : public ApplicationBase
{
public:
    // Inherit constructors
    using ApplicationBase::ApplicationBase;

private:
    std::unique_ptr<FlexrayDemoCommon::FlexrayNode> _flexrayNode;
    std::string _networkName = "PowerTrain1";
    bool _noWakeup = false;
    bool _noTxBuffers = false;

    void AddCommandLineArgs() override
    {
        GetCommandLineParser()->Add<CommandlineParser::Option>(
            "network", "N", _networkName, "-N, --network <name>",
            std::vector<std::string>{"Name of the Flexray network to use.", "Defaults to '" + _networkName + "'."});
        GetCommandLineParser()->Add<CommandlineParser::Flag>(
            "no-wakeup", "W", "-W, --no-wakeup",
            std::vector<std::string>{"Do not send a wakeup pattern before startup.",
                                     "In POC state Ready, allow coldstart and run directly."});
        GetCommandLineParser()->Add<CommandlineParser::Flag>(
            "no-tx-buffers", "T", "-T, --no-tx-buffers",
            std::vector<std::string>{"Configure no Tx buffers and send no payload; the key slot is still sent.",
                                     "Tx buffers from the participant configuration get no payload either.",
                                     "Use it for a coldstart helper, see the documentation."});
    }

    void EvaluateCommandLineArgs() override
    {
        _networkName = GetCommandLineParser()->Get<CommandlineParser::Option>("network").Value();
        _noWakeup = GetCommandLineParser()->Get<CommandlineParser::Flag>("no-wakeup").Value();
        _noTxBuffers = GetCommandLineParser()->Get<CommandlineParser::Flag>("no-tx-buffers").Value();
    }

    void CreateControllers() override
    {
        auto flexrayController = GetParticipant()->CreateFlexrayController("FlexrayController1", _networkName);

        FlexrayControllerConfig config = FlexrayDemoCommon::MakeControllerConfig();

        // The specific buffer configs for this node
        std::vector<FlexrayTxBufferConfig> bufferConfigs;
        FlexrayTxBufferConfig baseBufferCfg{};
        baseBufferCfg.offset = 0;
        baseBufferCfg.repetition = 1;
        baseBufferCfg.hasPayloadPreambleIndicator = false;
        baseBufferCfg.headerCrc = 5;
        baseBufferCfg.transmissionMode = FlexrayTransmissionMode::SingleShot;
        {
            FlexrayTxBufferConfig cfg = baseBufferCfg;
            cfg.channels = FlexrayChannel::AB;
            cfg.slotId = 40;
            bufferConfigs.push_back(cfg);
        }
        {
            FlexrayTxBufferConfig cfg = baseBufferCfg;
            cfg.channels = FlexrayChannel::A;
            cfg.slotId = 41;
            bufferConfigs.push_back(cfg);
        }
        {
            FlexrayTxBufferConfig cfg = baseBufferCfg;
            cfg.channels = FlexrayChannel::B;
            cfg.slotId = 42;
            bufferConfigs.push_back(cfg);
        }
        if (!_noTxBuffers)
        {
            config.bufferConfigs = bufferConfigs;
        }

        // The specific keyslotID for this node
        config.nodeParams.pKeySlotId = 40;

        _flexrayNode = std::make_unique<FlexrayDemoCommon::FlexrayNode>(flexrayController, std::move(config),
                                                                        GetLogger(), !_noWakeup);
    }

    void InitControllers() override
    {
        // Configuration is done via POC state
    }

    void DoWorkAsync() override
    {
        // No async mode for flexray
    }

    void DoWorkSync(std::chrono::nanoseconds now) override
    {
        _flexrayNode->DoAction(now);
    }
};

int main(int argc, char** argv)
{
    Arguments args{};
    args.participantName = "Node0";

    FlexrayNode0 app{args};
    app.SetupCommandLineArgs(argc, argv, "SIL Kit Demo - Flexray: Node0 of a two-node Flexray system",
                             {ApplicationBase::DefaultArg::Async});

    return app.Run();
}
