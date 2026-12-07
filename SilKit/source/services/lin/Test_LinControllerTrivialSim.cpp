// SPDX-FileCopyrightText: 2022 Vector Informatik GmbH
//
// SPDX-License-Identifier: MIT

#include "services/lin/LinController.hpp"

#include <chrono>
#include <functional>
#include <string>

#include "gmock/gmock.h"
#include "gtest/gtest.h"

#include "silkit/services/lin/string_utils.hpp"
#include "util/functional.hpp"

#include "services/lin/LinTestUtils.hpp"
#include "tracing/mock/MockTraceSink.hpp"

namespace {

using namespace std::chrono_literals;

using namespace testing;
using namespace SilKit::Core;
using namespace SilKit::Services;
using namespace SilKit::Services::Lin;
using namespace SilKit::Services::Lin::Tests;
using namespace SilKit::Util;

class Test_LinControllerTrivialSim : public testing::Test
{
protected:
    Test_LinControllerTrivialSim()
        : master(&participant, cfg, participant.GetTimeProvider())
        , slave1(&participant, cfg, participant.GetTimeProvider())
        , slave2(&participant, cfg, participant.GetTimeProvider())
    {
        frameStatusHandler = [this](ILinController* ctrl, const LinFrameStatusEvent& frameStatusEvent) {
            callbacks.FrameStatusHandler(ctrl, frameStatusEvent.frame, frameStatusEvent.status);
        };
        goToSleepHandler = [this](ILinController* ctrl, const LinGoToSleepEvent& /*goToSleepEvent*/) {
            callbacks.GoToSleepHandler(ctrl);
        };
        wakeupHandler = [this](ILinController* ctrl, const LinWakeupEvent& /*wakeupEvent*/) {
            callbacks.WakeupHandler(ctrl);
        };
        slaveConfigurationHandler =
            [this](ILinController* ctrl,
                   const SilKit::Experimental::Services::Lin::LinSlaveConfigurationEvent& /*slaveConfigurationEvent*/) {
            callbacks.LinSlaveConfigurationHandler(ctrl);
        };

        master.SetServiceDescriptor(addr1);

        ON_CALL(participant.mockTimeProvider, Now()).WillByDefault(testing::Return(35s));

        slave1.SetServiceDescriptor(addr2);
        slave2.SetServiceDescriptor(addr3);
    }


protected:
    const ServiceDescriptor addr1{"p1", "n1", "c1", 5};
    const ServiceDescriptor addr2{"p2", "n1", "c1", 8};
    const ServiceDescriptor addr3{"p3", "n1", "c1", 13};

    SilKit::Config::LinController cfg;
    LinMockParticipant participant;
    LinController master;
    LinController slave1;
    LinController slave2;
    Callbacks callbacks;
    LinController::FrameStatusHandler frameStatusHandler;
    LinController::GoToSleepHandler goToSleepHandler;
    LinController::WakeupHandler wakeupHandler;
    SilKit::Experimental::Services::Lin::LinSlaveConfigurationHandler slaveConfigurationHandler;
    SilKit::Tests::MockTraceSink traceSink;
};


TEST_F(Test_LinControllerTrivialSim, throw_on_inactive_init)
{
    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Inactive);
    EXPECT_THROW(master.Init(config), SilKit::StateError);
}

TEST_F(Test_LinControllerTrivialSim, throw_on_duplicate_init)
{
    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Master);

    master.Init(config);
    EXPECT_THROW(master.Init(config), SilKit::StateError);
}

TEST_F(Test_LinControllerTrivialSim, send_frame_with_configured_master_response)
{
    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Master);
    LinFrameResponse response;
    LinFrame frame = MakeFrame(17, LinChecksumModel::Enhanced, 4, {1, 2, 3, 4, 5, 6, 7, 8});
    response.frame = frame;
    response.responseMode = LinFrameResponseMode::TxUnconditional;
    config.frameResponses.push_back(response);
    master.Init(config);

    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    EXPECT_CALL(participant, SendMsg(&master, A<const LinSendFrameHeaderRequest&>())).Times(1);
    master.SendFrame(frame, LinFrameResponseType::MasterResponse);
}

TEST_F(Test_LinControllerTrivialSim, send_frame_with_unconfigured_master_response)
{
    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Master);
    master.Init(config);
    master.AddFrameStatusHandler(frameStatusHandler);

    // Master reconfiguration ok
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    EXPECT_CALL(participant, SendMsg(&master, A<const LinSendFrameHeaderRequest&>())).Times(1);
    LinFrame frame = MakeFrame(17, LinChecksumModel::Enhanced, 4, {1, 2, 3, 4, 5, 6, 7, 8});
    master.SendFrame(frame, LinFrameResponseType::MasterResponse);
}

TEST_F(Test_LinControllerTrivialSim, send_frame_with_one_slave_response_via_slave_config)
{
    // Configure Slave 1
    auto slaveConfig = ToWire(MakeControllerConfig(LinControllerMode::Slave));
    LinFrame frame = MakeFrame(17, LinChecksumModel::Enhanced);
    LinFrameResponse response;
    response.frame = frame;
    response.responseMode = LinFrameResponseMode::TxUnconditional;
    slaveConfig.frameResponses.push_back(response);
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    master.ReceiveMsg(&slave1, slaveConfig);

    // Configure Master
    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Master);

    master.Init(config);

    // Send Frame
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    EXPECT_CALL(participant, SendMsg(&master, A<const LinSendFrameHeaderRequest&>())).Times(1);
    master.SendFrame(frame, LinFrameResponseType::SlaveResponse);
}

TEST_F(Test_LinControllerTrivialSim, send_frame_with_one_slave_response_via_slave_response_update)
{
    // Init Master
    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Master);

    master.Init(config);

    // Let master know about slave
    auto slaveConfig = ToWire(MakeControllerConfig(LinControllerMode::Slave));
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    master.ReceiveMsg(&slave1, slaveConfig);

    // LinFrameResponseUpdate from Slave
    LinFrame frame = MakeFrame(17, LinChecksumModel::Enhanced);
    LinFrameResponseUpdate responsesUpdate;
    LinFrameResponse response;
    response.frame = frame;
    response.responseMode = LinFrameResponseMode::TxUnconditional;
    responsesUpdate.frameResponses.push_back(response);
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    master.ReceiveMsg(&slave1, responsesUpdate);

    // Send Frame
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    EXPECT_CALL(participant, SendMsg(&master, A<const LinSendFrameHeaderRequest&>())).Times(1);
    master.SendFrame(frame, LinFrameResponseType::SlaveResponse);
}

TEST_F(Test_LinControllerTrivialSim, send_frame_slave_response_undefined_datalength)
{
    // Init Master
    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Master);

    master.Init(config);

    // Let master know about slave
    auto slaveConfig = ToWire(MakeControllerConfig(LinControllerMode::Slave));
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    master.ReceiveMsg(&slave1, slaveConfig);

    // LinFrameResponseUpdate from Slave
    LinFrame frame = MakeFrame(17, LinChecksumModel::Enhanced);
    LinFrameResponseUpdate responsesUpdate;
    LinFrameResponse response;
    response.frame = frame;
    response.responseMode = LinFrameResponseMode::TxUnconditional;
    responsesUpdate.frameResponses.push_back(response);
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    master.ReceiveMsg(&slave1, responsesUpdate);

    // Send Frame
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    EXPECT_CALL(participant, SendMsg(&master, A<const LinSendFrameHeaderRequest&>())).Times(1);
    master.SendFrame(frame, LinFrameResponseType::SlaveResponse);
}

TEST_F(Test_LinControllerTrivialSim, send_frame_with_unconfigured_slave_response)
{
    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Master);

    master.Init(config);
    master.AddFrameStatusHandler(frameStatusHandler);

    LinFrame frame = MakeFrame(17);
    EXPECT_CALL(callbacks, FrameStatusHandler(&master, A<const LinFrame&>(), LinFrameStatus::LIN_RX_NO_RESPONSE))
        .Times(1);
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);

    master.SendFrame(frame, LinFrameResponseType::SlaveResponse);
}


TEST_F(Test_LinControllerTrivialSim, send_frame_with_multiple_slave_responses)
{
    // Configure Slave 1
    auto slaveConfig = ToWire(MakeControllerConfig(LinControllerMode::Slave));
    LinFrameResponse response;
    response.frame = MakeFrame(17, LinChecksumModel::Enhanced, 4, {1, 2, 3, 4, 5, 6, 7, 8});
    response.responseMode = LinFrameResponseMode::TxUnconditional;
    slaveConfig.frameResponses.push_back(response);
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    master.ReceiveMsg(&slave1, slaveConfig);

    // Configure Slave 2
    slaveConfig.frameResponses[0].frame = MakeFrame(17, LinChecksumModel::Classic, 2, {0, 1, 0, 1, 0, 1, 0, 1});
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    master.ReceiveMsg(&slave2, slaveConfig);

    // Configure Master
    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Master);

    master.Init(config);
    master.AddFrameStatusHandler(frameStatusHandler);

    // Send Frame
    LinFrame frame = MakeFrame(17, LinChecksumModel::Enhanced);
    EXPECT_CALL(participant, SendMsg(&master, ATransmissionWith(LinFrameStatus::LIN_RX_ERROR, 35s))).Times(1);
    EXPECT_CALL(callbacks, FrameStatusHandler(&master, A<const LinFrame&>(), LinFrameStatus::LIN_RX_ERROR)).Times(1);
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(2);
    master.SendFrame(frame, LinFrameResponseType::SlaveResponse);
}

TEST_F(Test_LinControllerTrivialSim, send_frame_with_master_and_slave_responses)
{
    // Configure Slave 1
    auto slaveConfig = ToWire(MakeControllerConfig(LinControllerMode::Slave));
    LinFrameResponse slaveResponse;
    slaveResponse.frame = MakeFrame(17, LinChecksumModel::Enhanced, 4, {1, 2, 3, 4, 5, 6, 7, 8});
    slaveResponse.responseMode = LinFrameResponseMode::TxUnconditional;
    slaveConfig.frameResponses.push_back(slaveResponse);
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    master.ReceiveMsg(&slave1, slaveConfig);

    // Configure Master
    LinControllerConfig masterConfig = MakeControllerConfig(LinControllerMode::Master);

    master.Init(masterConfig);
    master.AddFrameStatusHandler(frameStatusHandler);

    // Dupicate TX config causes TX/RX error with SendFrame
    EXPECT_CALL(participant, SendMsg(&master, ATransmissionWith(LinFrameStatus::LIN_RX_ERROR, 35s)))
        .Times(1); // Outgoing LIN_RX_ERROR
    EXPECT_CALL(callbacks, FrameStatusHandler(&master, A<const LinFrame&>(), LinFrameStatus::LIN_TX_ERROR))
        .Times(1); // Ack with LIN_TX_ERROR
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(2);

    LinFrame masterFrame = MakeFrame(17, LinChecksumModel::Enhanced, 4, {1, 2, 3, 4, 5, 6, 7, 8});
    master.SendFrame(masterFrame, LinFrameResponseType::MasterResponse);
}


TEST_F(Test_LinControllerTrivialSim, send_frame_slave_to_slave_receive_tx)
{
    // Configure Slave 1
    auto slaveConfig = ToWire(MakeControllerConfig(LinControllerMode::Slave));
    LinFrameResponse slaveResponse;
    slaveResponse.frame = MakeFrame(17, LinChecksumModel::Enhanced, 4, {1, 2, 3, 4, 5, 6, 7, 8});
    slaveResponse.responseMode = LinFrameResponseMode::TxUnconditional;
    slaveConfig.frameResponses.push_back(slaveResponse);
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    master.ReceiveMsg(&slave1, slaveConfig);

    // Init Master
    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Master);

    master.Init(config);
    master.AddFrameStatusHandler(frameStatusHandler);

    // Send SlaveToSlave
    EXPECT_CALL(callbacks, FrameStatusHandler(&master, slaveResponse.frame, LinFrameStatus::LIN_TX_OK));
    EXPECT_CALL(participant, SendMsg(&master, A<const LinSendFrameHeaderRequest&>())).Times(1);
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(2);
    master.SendFrame(slaveResponse.frame, LinFrameResponseType::SlaveToSlave);
}


TEST_F(Test_LinControllerTrivialSim, send_frame_header_with_master_and_slave_responses)
{
    // Configure Slave 1
    auto slaveConfig = ToWire(MakeControllerConfig(LinControllerMode::Slave));
    LinFrameResponse slaveResponse;
    slaveResponse.frame = MakeFrame(17, LinChecksumModel::Enhanced, 4, {1, 2, 3, 4, 5, 6, 7, 8});
    slaveResponse.responseMode = LinFrameResponseMode::TxUnconditional;
    slaveConfig.frameResponses.push_back(slaveResponse);
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    master.ReceiveMsg(&slave1, slaveConfig);

    // Configure Master
    auto masterConfig = MakeControllerConfig(LinControllerMode::Master);

    masterConfig.frameResponses.push_back(slaveResponse); // Duplicate TxUnconditional
    master.Init(masterConfig);
    master.AddFrameStatusHandler(frameStatusHandler);

    // Dupicate TX config causes TX/RX error with SendFrameHeader
    EXPECT_CALL(participant, SendMsg(&master, ATransmissionWith(LinFrameStatus::LIN_RX_ERROR, 35s)))
        .Times(1); // Outgoing LIN_RX_ERROR
    EXPECT_CALL(callbacks, FrameStatusHandler(&master, A<const LinFrame&>(), LinFrameStatus::LIN_TX_ERROR))
        .Times(1); // Ack with LIN_TX_ERROR
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(2);
    master.SendFrameHeader(17);
}

TEST_F(Test_LinControllerTrivialSim, send_frame_with_one_slave_sleeping)
{
    // Configure Slave 1
    auto slaveConfig = ToWire(MakeControllerConfig(LinControllerMode::Slave));
    LinFrameResponse response;
    response.frame = MakeFrame(17, LinChecksumModel::Enhanced, 4, {1, 2, 3, 4, 5, 6, 7, 8});
    response.responseMode = LinFrameResponseMode::TxUnconditional;
    slaveConfig.frameResponses.push_back(response);
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    master.ReceiveMsg(&slave1, slaveConfig);

    LinControllerStatusUpdate slaveStatus;
    slaveStatus.status = LinControllerStatus::Sleep;
    master.ReceiveMsg(&slave1, slaveStatus);

    // Configure Master
    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Master);
    master.Init(config);
    master.AddFrameStatusHandler(frameStatusHandler);

    // Send Frame
    LinFrame frame = MakeFrame(17, LinChecksumModel::Enhanced);
    EXPECT_CALL(participant, SendMsg(&master, ATransmissionWith(LinFrameStatus::LIN_RX_NO_RESPONSE, 35s))).Times(1);
    EXPECT_CALL(callbacks, FrameStatusHandler(&master, AFrameWithId(17), LinFrameStatus::LIN_RX_NO_RESPONSE)).Times(1);
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(2);
    master.SendFrame(frame, LinFrameResponseType::SlaveResponse);
}

TEST_F(Test_LinControllerTrivialSim, send_frame_header_with_unconfigured_response)
{
    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Master);

    master.Init(config);
    master.AddFrameStatusHandler(frameStatusHandler);

    LinFrame frame = MakeFrame(17);
    EXPECT_CALL(participant, SendMsg(&master, ATransmissionWith(LinFrameStatus::LIN_RX_NO_RESPONSE, 35s))).Times(1);
    EXPECT_CALL(callbacks, FrameStatusHandler(&master, frame, LinFrameStatus::LIN_RX_NO_RESPONSE)).Times(1);
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(2); // 1x LinTransmission, 1x local ack
    master.SendFrameHeader(frame.id);

    // Slave without RX receives transmission with LinFrameStatus::LIN_RX_NO_RESPONSE
    LinControllerConfig slaveConfig = MakeControllerConfig(LinControllerMode::Slave);
    EXPECT_CALL(participant, SendMsg(&slave1, A<const WireLinControllerConfig&>())).Times(1);
    slave1.Init(slaveConfig);
    slave1.AddFrameStatusHandler(frameStatusHandler);
    slave1.ReceiveMsg(&master, LinTransmission{35s, frame, LinFrameStatus::LIN_RX_NO_RESPONSE});
}

TEST_F(Test_LinControllerTrivialSim, receive_frame_wrong_checksum)
{
    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Master);
    LinFrame configuredFrame = MakeFrame(17, LinChecksumModel::Enhanced); // Configure with Enhanced
    configuredFrame.dataLength = 8;
    configuredFrame.data = {1, 2, 3, 4, 5, 6, 7, 8};
    LinFrameResponse response;
    response.frame = configuredFrame;
    response.responseMode = LinFrameResponseMode::Rx;
    config.frameResponses.push_back(response);

    master.Init(config);
    master.AddFrameStatusHandler(frameStatusHandler);

    LinFrame receivedFrame = MakeFrame(configuredFrame.id, LinChecksumModel::Classic); // Receive with Classic
    receivedFrame.dataLength = configuredFrame.dataLength;

    EXPECT_CALL(callbacks, FrameStatusHandler(&master, receivedFrame, LinFrameStatus::LIN_RX_ERROR)).Times(1);
    master.ReceiveMsg(&slave1, LinTransmission{35s, receivedFrame, LinFrameStatus::LIN_RX_OK});
}

TEST_F(Test_LinControllerTrivialSim, receive_frame_wrong_datalength)
{
    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Master);
    LinFrame configuredFrame = MakeFrame(17, LinChecksumModel::Enhanced);
    configuredFrame.dataLength = 8; // Configure with 8
    configuredFrame.data = {1, 2, 3, 4, 5, 6, 7, 8};
    LinFrameResponse response;
    response.frame = configuredFrame;
    response.responseMode = LinFrameResponseMode::Rx;
    config.frameResponses.push_back(response);

    master.Init(config);
    master.AddFrameStatusHandler(frameStatusHandler);

    LinFrame receivedFrame = MakeFrame(configuredFrame.id, LinChecksumModel::Classic);
    receivedFrame.dataLength = 7; // Receive with 7

    EXPECT_CALL(callbacks, FrameStatusHandler(&master, receivedFrame, LinFrameStatus::LIN_RX_ERROR)).Times(1);
    master.ReceiveMsg(&slave1, LinTransmission{35s, receivedFrame, LinFrameStatus::LIN_RX_OK});
}

TEST_F(Test_LinControllerTrivialSim, receive_frame_overwrite_checksum_and_datalength)
{
    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Master);
    LinFrame configuredFrame =
        MakeFrame(17, LinChecksumModel::Unknown, LinDataLengthUnknown); // Configure with Undefined
    LinFrameResponse response;
    response.frame = configuredFrame;
    response.responseMode = LinFrameResponseMode::Rx;
    config.frameResponses.push_back(response);

    master.Init(config);
    master.AddFrameStatusHandler(frameStatusHandler);

    LinFrame receivedFrame = MakeFrame(configuredFrame.id, LinChecksumModel::Classic); // Receive with Classic
    receivedFrame.dataLength = 4;

    EXPECT_CALL(callbacks, FrameStatusHandler(&master, receivedFrame, LinFrameStatus::LIN_RX_OK))
        .Times(1); // Receive ok
    master.ReceiveMsg(&slave1, LinTransmission{35s, receivedFrame, LinFrameStatus::LIN_RX_OK});

    // No overwrite of configured response
    EXPECT_EQ(master.GetThisLinNode().responses[receivedFrame.id].frame.checksumModel, configuredFrame.checksumModel);
    EXPECT_EQ(master.GetThisLinNode().responses[receivedFrame.id].frame.dataLength, configuredFrame.dataLength);
}


TEST_F(Test_LinControllerTrivialSim, send_frame_header_with_master_tx_slave_rx)
{
    // Master Tx on 17 with preinitialized payload
    auto masterConfig = MakeControllerConfig(LinControllerMode::Master);
    LinFrame frame = MakeFrame(17, LinChecksumModel::Enhanced);
    frame.dataLength = 8;
    frame.data = {1, 2, 3, 4, 5, 6, 7, 8};
    LinFrameResponse response;
    response.frame = frame;
    response.responseMode = LinFrameResponseMode::TxUnconditional;
    masterConfig.frameResponses.push_back(response);

    master.Init(masterConfig);
    master.AddFrameStatusHandler(frameStatusHandler);

    // Slaves receives the config
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    slave1.ReceiveMsg(&master, ToWire(masterConfig));

    // Slave Rx on 17
    LinControllerConfig slaveConfig = MakeControllerConfig(LinControllerMode::Slave);
    response.responseMode = LinFrameResponseMode::Rx;
    slaveConfig.frameResponses.push_back(response);
    EXPECT_CALL(participant, SendMsg(&slave1, A<const WireLinControllerConfig&>())).Times(1);
    slave1.Init(slaveConfig);
    slave1.AddFrameStatusHandler(frameStatusHandler);

    // Master receives the config
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    master.ReceiveMsg(&slave1, ToWire(slaveConfig));

    // Master sends the header
    EXPECT_CALL(participant, SendMsg(&master, AHeaderRequestWithId(frame.id))).Times(1);
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    master.SendFrameHeader(frame.id);

    // Master response: Expect sending the LinTransmission with RX_OK and FrameStatusUpdate with TX_OK on master
    EXPECT_CALL(participant, SendMsg(&master, ATransmissionWith(frame, LinFrameStatus::LIN_RX_OK, 35s))).Times(1);
    EXPECT_CALL(callbacks, FrameStatusHandler(&master, frame, LinFrameStatus::LIN_TX_OK)).Times(1);
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    master.ReceiveMsg(&master, LinSendFrameHeaderRequest{35s, frame.id});

    // Slave also receives the LinSendFrameHeaderRequest but generates no LinTransmission
    EXPECT_CALL(participant, SendMsg(&slave1, testing::A<const LinTransmission&>())).Times(0);
    slave1.ReceiveMsg(&master, LinSendFrameHeaderRequest{35s, frame.id});

    // Slave calls FrameStatusHandler with RX on reception
    EXPECT_CALL(callbacks, FrameStatusHandler(&slave1, frame, LinFrameStatus::LIN_RX_OK)).Times(1);
    slave1.ReceiveMsg(&master, LinTransmission{35s, frame, LinFrameStatus::LIN_RX_OK});
}

TEST_F(Test_LinControllerTrivialSim, send_frame_header_with_master_rx_slave_tx)
{
    // Master Rx on 17 with preinitialized payload
    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Master);
    LinFrame frame = MakeFrame(17, LinChecksumModel::Enhanced);
    frame.dataLength = 8;
    frame.data = {1, 2, 3, 4, 5, 6, 7, 8};
    LinFrameResponse response;
    response.frame = frame;
    response.responseMode = LinFrameResponseMode::Rx;
    config.frameResponses.push_back(response);
    master.Init(config);
    master.AddFrameStatusHandler(frameStatusHandler);

    // Slaves receives the config
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    slave1.ReceiveMsg(&master, ToWire(config));

    // Slave Tx on 17
    LinControllerConfig slaveConfig = MakeControllerConfig(LinControllerMode::Slave);
    response.responseMode = LinFrameResponseMode::TxUnconditional;
    slaveConfig.frameResponses.push_back(response);
    EXPECT_CALL(participant, SendMsg(&slave1, A<const WireLinControllerConfig&>())).Times(1);
    slave1.Init(slaveConfig);
    slave1.AddFrameStatusHandler(frameStatusHandler);

    // Master receives the config
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    master.ReceiveMsg(&slave1, ToWire(slaveConfig));

    // Master sends the header
    EXPECT_CALL(participant, SendMsg(&master, AHeaderRequestWithId(frame.id))).Times(1);
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    master.SendFrameHeader(frame.id);

    // Slave response: Expect sending the LinTransmission with RX_OK and FrameStatusUpdate with TX_OK on slave
    EXPECT_CALL(participant, SendMsg(&slave1, ATransmissionWith(frame, LinFrameStatus::LIN_RX_OK, 35s))).Times(1);
    EXPECT_CALL(callbacks, FrameStatusHandler(&slave1, frame, LinFrameStatus::LIN_TX_OK)).Times(1);
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    slave1.ReceiveMsg(&master, LinSendFrameHeaderRequest{35s, frame.id});

    // Master also receives the LinSendFrameHeaderRequest but generates no LinTransmission
    EXPECT_CALL(participant, SendMsg(&master, testing::A<const LinTransmission&>())).Times(0);
    master.ReceiveMsg(&slave1, LinSendFrameHeaderRequest{35s, frame.id});

    // Master calls FrameStatusHandler with RX on reception
    EXPECT_CALL(callbacks, FrameStatusHandler(&master, frame, LinFrameStatus::LIN_RX_OK)).Times(1);
    master.ReceiveMsg(&slave1, LinTransmission{35s, frame, LinFrameStatus::LIN_RX_OK});
}

TEST_F(Test_LinControllerTrivialSim, trigger_slave_callbacks)
{
    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Master);
    LinFrameResponse response;
    response.frame = MakeFrame(17, LinChecksumModel::Enhanced, 4);
    response.responseMode = LinFrameResponseMode::Rx;
    config.frameResponses.push_back(response);
    LinFrame txFrame = MakeFrame(18, LinChecksumModel::Classic, 2, {1, 2, 0, 0, 0, 0, 0, 0});
    response.frame = txFrame;
    response.responseMode = LinFrameResponseMode::TxUnconditional;
    config.frameResponses.push_back(response);
    master.Init(config);
    master.AddFrameStatusHandler(frameStatusHandler);

    // Receive LinTransmission
    LinTransmission transmission;

    // Expect LIN_RX_OK
    transmission.frame = MakeFrame(17, LinChecksumModel::Enhanced, 4, {1, 2, 3, 4, 0, 0, 0, 0});
    transmission.status = LinFrameStatus::LIN_RX_OK;
    EXPECT_CALL(callbacks, FrameStatusHandler(&master, transmission.frame, LinFrameStatus::LIN_RX_OK)).Times(1);
    master.ReceiveMsg(&slave1, transmission);

    // Expect LIN_RX_ERROR due to dataLength mismatch
    transmission.frame = MakeFrame(17, LinChecksumModel::Enhanced, 2, {1, 2, 0, 0, 0, 0, 0, 0});
    transmission.status = LinFrameStatus::LIN_RX_OK;
    EXPECT_CALL(callbacks, FrameStatusHandler(&master, transmission.frame, LinFrameStatus::LIN_RX_ERROR)).Times(1);
    master.ReceiveMsg(&slave1, transmission);

    // Expect LIN_RX_ERROR due to checksumModel mismatch
    transmission.frame = MakeFrame(17, LinChecksumModel::Classic, 4, {1, 2, 3, 4, 0, 0, 0, 0});
    transmission.status = LinFrameStatus::LIN_RX_OK;
    EXPECT_CALL(callbacks, FrameStatusHandler(&master, transmission.frame, LinFrameStatus::LIN_RX_ERROR)).Times(1);
    master.ReceiveMsg(&slave1, transmission);

    // Expect LIN_TX_OK
    EXPECT_CALL(callbacks, FrameStatusHandler(&master, txFrame, LinFrameStatus::LIN_TX_OK)).Times(1);
    transmission.frame = txFrame;
    master.ReceiveMsg(&slave1, transmission);

    // Expect no callback with LIN_RX_NO_RESPONSE
    EXPECT_CALL(callbacks, FrameStatusHandler(&master, A<const LinFrame&>(), LinFrameStatus::LIN_RX_NO_RESPONSE))
        .Times(0);
    transmission.frame.id = 19;
    master.ReceiveMsg(&slave1, transmission);
}

TEST_F(Test_LinControllerTrivialSim, trigger_slave_configuration_handler)
{
    master.Init(MakeControllerConfig(LinControllerMode::Master));
    master.AddLinSlaveConfigurationHandler(slaveConfigurationHandler);

    LinFrameResponse response1;
    response1.frame = MakeFrame(17, LinChecksumModel::Enhanced);
    response1.responseMode = LinFrameResponseMode::Rx;
    LinFrameResponse response2;
    response2.frame = MakeFrame(19, LinChecksumModel::Classic);
    response2.responseMode = LinFrameResponseMode::TxUnconditional;

    LinControllerConfig slaveCfg = MakeControllerConfig(LinControllerMode::Slave);
    slaveCfg.frameResponses.push_back(response1);
    slaveCfg.frameResponses.push_back(response2);

    EXPECT_CALL(callbacks, LinSlaveConfigurationHandler(&master)).Times(1);
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    master.ReceiveMsg(&slave1, ToWire(slaveCfg));
}

TEST_F(Test_LinControllerTrivialSim, go_to_sleep)
{
    master.Init(MakeControllerConfig(LinControllerMode::Master));

    EXPECT_CALL(participant, SendMsg(&master, ATransmissionWith(GoToSleepFrame(), LinFrameStatus::LIN_RX_OK, 35s))).Times(1);
    EXPECT_CALL(participant, SendMsg(&master, AControllerStatusUpdateWith(LinControllerStatus::Sleep, 35s))).Times(1);
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(2);
    master.GoToSleep();
}

TEST_F(Test_LinControllerTrivialSim, go_to_sleep_internal)
{
    master.Init(MakeControllerConfig(LinControllerMode::Master));

    EXPECT_CALL(participant, SendMsg(&master, ATransmissionWith(GoToSleepFrame(), LinFrameStatus::LIN_RX_OK, 35s))).Times(0);
    EXPECT_CALL(participant, SendMsg(&master, AControllerStatusUpdateWith(LinControllerStatus::Sleep, 35s))).Times(1);
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);

    master.GoToSleepInternal();
}

TEST_F(Test_LinControllerTrivialSim, call_gotosleep_handler)
{
    EXPECT_CALL(participant, SendMsg(&slave1, A<const WireLinControllerConfig&>())).Times(1);
    slave1.Init(MakeControllerConfig(LinControllerMode::Slave));
    slave1.AddGoToSleepHandler(goToSleepHandler);

    LinTransmission goToSleep;
    goToSleep.frame = GoToSleepFrame();
    goToSleep.status = LinFrameStatus::LIN_TX_OK;
    EXPECT_CALL(callbacks, GoToSleepHandler(&slave1)).Times(1);
    slave1.ReceiveMsg(&master, goToSleep);
}

TEST_F(Test_LinControllerTrivialSim, not_call_gotosleep_handler)
{
    master.Init(MakeControllerConfig(LinControllerMode::Master));
    master.AddFrameStatusHandler(frameStatusHandler);
    master.AddGoToSleepHandler(goToSleepHandler);

    EXPECT_CALL(callbacks, FrameStatusHandler(&master, A<const LinFrame&>(), _)).Times(0); // No response configured
    EXPECT_CALL(callbacks, GoToSleepHandler(&master)).Times(0);

    LinTransmission goToSleep;
    goToSleep.frame = GoToSleepFrame();
    goToSleep.frame.data[0] = 1; // Invalid GoToSleep-Frame
    goToSleep.status = LinFrameStatus::LIN_RX_OK;

    master.ReceiveMsg(&slave1, goToSleep);
}

TEST_F(Test_LinControllerTrivialSim, wake_up)
{
    master.Init(MakeControllerConfig(LinControllerMode::Master));

    EXPECT_CALL(participant, SendMsg(&master, A<const LinWakeupPulse&>())).Times(1);
    EXPECT_CALL(participant, SendMsg(&master, AControllerStatusUpdateWith(LinControllerStatus::Operational, 35s))).Times(1);
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(2);

    master.Wakeup();
}

TEST_F(Test_LinControllerTrivialSim, wake_up_internal)
{
    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Master);
    master.Init(config);

    EXPECT_CALL(participant, SendMsg(&master, A<const LinWakeupPulse&>())).Times(0);
    EXPECT_CALL(participant, SendMsg(&master, AControllerStatusUpdateWith(LinControllerStatus::Operational, 35s))).Times(1);
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);

    master.WakeupInternal();
}


TEST_F(Test_LinControllerTrivialSim, call_wakeup_handler)
{
    master.Init(MakeControllerConfig(LinControllerMode::Master));
    master.AddFrameStatusHandler(frameStatusHandler);
    master.AddWakeupHandler(wakeupHandler);

    EXPECT_CALL(callbacks, FrameStatusHandler(&master, A<const LinFrame&>(), _)).Times(0);
    EXPECT_CALL(callbacks, WakeupHandler(&master)).Times(1);

    LinWakeupPulse wakeupPulse;

    master.ReceiveMsg(&slave1, wakeupPulse);
}

TEST_F(Test_LinControllerTrivialSim, receive_frame_unknown_checksum)
{
    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Master);
    LinFrame configuredFrame = MakeFrame(17, LinChecksumModel::Enhanced, 4); // Configure with Enhanced
    LinFrameResponse response;
    response.frame = configuredFrame;
    response.responseMode = LinFrameResponseMode::Rx;
    config.frameResponses.push_back(response);

    slave1.Init(config);
    slave1.AddFrameStatusHandler(frameStatusHandler);

    LinFrame receivedFrame = MakeFrame(configuredFrame.id, LinChecksumModel::Unknown); // Receive with Unknown
    receivedFrame.dataLength = 4;

    EXPECT_CALL(callbacks, FrameStatusHandler(&slave1, receivedFrame, LinFrameStatus::LIN_RX_OK))
        .Times(1); // Receive ok
    slave1.ReceiveMsg(&master, LinTransmission{35s, receivedFrame, LinFrameStatus::LIN_RX_OK});
}

TEST_F(Test_LinControllerTrivialSim, send_frame_master_response_throw_on_unitialized_datalength)
{
    master.Init(MakeControllerConfig(LinControllerMode::Master));

    // SendFrame configures TX on Master
    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    EXPECT_CALL(participant, SendMsg(&master, A<const LinSendFrameHeaderRequest&>())).Times(1);
    LinFrame frame = MakeFrame(17, LinChecksumModel::Classic, LinDataLengthUnknown);
    master.SendFrame(frame, LinFrameResponseType::MasterResponse);

    EXPECT_THROW(master.ReceiveMsg(&master, LinSendFrameHeaderRequest{35s, frame.id}), SilKit::StateError);
}

TEST_F(Test_LinControllerTrivialSim, go_to_sleep_throw_uninitialized)
{
    EXPECT_THROW(master.GoToSleep(), SilKit::StateError);
}

TEST_F(Test_LinControllerTrivialSim, go_to_sleep_internal_throw_uninitialized)
{
    EXPECT_THROW(master.GoToSleepInternal(), SilKit::StateError);
}

TEST_F(Test_LinControllerTrivialSim, wake_up_throw_uninitialized)
{
    EXPECT_THROW(master.Wakeup(), SilKit::StateError);
}

TEST_F(Test_LinControllerTrivialSim, send_frame_throw_unitialized)
{
    EXPECT_THROW(master.SendFrame({}, LinFrameResponseType::MasterResponse), SilKit::StateError);
}

TEST_F(Test_LinControllerTrivialSim, send_frame_header_throw_unitialized)
{
    EXPECT_THROW(master.SendFrameHeader({}), SilKit::StateError);
}

TEST_F(Test_LinControllerTrivialSim, update_tx_buffer_throw_unitialized)
{
    EXPECT_THROW(master.UpdateTxBuffer({}), SilKit::StateError);
}

TEST_F(Test_LinControllerTrivialSim, wake_up_internal_throw_uninitialized)
{
    EXPECT_THROW(master.WakeupInternal(), SilKit::StateError);
}

TEST_F(Test_LinControllerTrivialSim, set_frame_response_throw_uninitialized)
{
    EXPECT_THROW(master.SetFrameResponse({}), SilKit::StateError);
}

TEST_F(Test_LinControllerTrivialSim, add_remove_handler)
{
    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Master);
    LinFrameResponse response;
    response.frame = MakeFrame(17, LinChecksumModel::Enhanced, 4);
    response.responseMode = LinFrameResponseMode::Rx;
    config.frameResponses.push_back(response);
    master.Init(config);

    const int numHandlers = 10;
    std::vector<SilKit::Services::HandlerId> handlerIds;
    for (int i = 0; i < numHandlers; i++)
    {
        handlerIds.push_back(master.AddFrameStatusHandler(frameStatusHandler));
    }

    // Receive LinTransmission
    LinTransmission transmission;

    // Expect LIN_RX_OK
    transmission.frame = MakeFrame(17, LinChecksumModel::Enhanced, 4, {1, 2, 3, 4, 0, 0, 0, 0});
    transmission.status = LinFrameStatus::LIN_RX_OK;
    EXPECT_CALL(callbacks, FrameStatusHandler(&master, transmission.frame, LinFrameStatus::LIN_RX_OK))
        .Times(numHandlers);

    master.ReceiveMsg(&slave1, transmission);

    for (auto&& handlerId : handlerIds)
    {
        master.RemoveFrameStatusHandler(handlerId);
    }

    EXPECT_CALL(callbacks, FrameStatusHandler(&master, transmission.frame, LinFrameStatus::LIN_RX_OK)).Times(0);
    master.ReceiveMsg(&slave1, transmission);
}

// An inactive (not initialized) controller ignores received transmissions, only warned.
TEST_F(Test_LinControllerTrivialSim, receive_transmission_while_inactive_is_ignored)
{
    // No Init(): the controller is still inactive
    master.AddFrameStatusHandler(frameStatusHandler);

    LinTransmission transmission;
    transmission.frame = MakeFrame(17, LinChecksumModel::Enhanced, 4, {1, 2, 3, 4, 0, 0, 0, 0});
    transmission.status = LinFrameStatus::LIN_RX_OK;

    EXPECT_CALL(callbacks, FrameStatusHandler(_, _, _)).Times(0);
    master.ReceiveMsg(&slave1, transmission);
}

// A sleeping controller ignores received transmissions, only warned.
TEST_F(Test_LinControllerTrivialSim, receive_transmission_while_sleeping_is_ignored)
{
    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Master);
    LinFrameResponse response;
    response.frame = MakeFrame(17, LinChecksumModel::Enhanced, 4);
    response.responseMode = LinFrameResponseMode::Rx;
    config.frameResponses.push_back(response);
    master.Init(config);
    master.AddFrameStatusHandler(frameStatusHandler);
    master.GoToSleepInternal();

    LinTransmission transmission;
    transmission.frame = MakeFrame(17, LinChecksumModel::Enhanced, 4, {1, 2, 3, 4, 0, 0, 0, 0});
    transmission.status = LinFrameStatus::LIN_RX_OK;

    EXPECT_CALL(callbacks, FrameStatusHandler(_, _, _)).Times(0);
    master.ReceiveMsg(&slave1, transmission);
}

// Received transmissions with a data length above 8 are ignored, only warned.
TEST_F(Test_LinControllerTrivialSim, receive_transmission_with_invalid_datalength_is_ignored)
{
    // Configure reception on the ID with an unknown data length. Without the data length check, the transmission
    // would be accepted and the handler would be called.
    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Master);
    LinFrameResponse response;
    response.frame = MakeFrame(17, LinChecksumModel::Enhanced, LinDataLengthUnknown);
    response.responseMode = LinFrameResponseMode::Rx;
    config.frameResponses.push_back(response);
    master.Init(config);
    master.AddFrameStatusHandler(frameStatusHandler);

    LinTransmission transmission;
    transmission.frame = MakeFrame(17, LinChecksumModel::Enhanced, 9);
    transmission.status = LinFrameStatus::LIN_RX_OK;

    EXPECT_CALL(callbacks, FrameStatusHandler(_, _, _)).Times(0);
    master.ReceiveMsg(&slave1, transmission);
}

// Received transmissions with a LIN ID above 63 are ignored, only warned.
TEST_F(Test_LinControllerTrivialSim, receive_transmission_with_invalid_id_is_ignored)
{
    master.Init(MakeControllerConfig(LinControllerMode::Master));
    master.AddFrameStatusHandler(frameStatusHandler);

    LinTransmission transmission;
    transmission.frame = MakeFrame(64, LinChecksumModel::Enhanced, 4);
    transmission.status = LinFrameStatus::LIN_RX_OK;

    EXPECT_CALL(callbacks, FrameStatusHandler(_, _, _)).Times(0);
    master.ReceiveMsg(&slave1, transmission);
}

// SetFrameResponse ignores reconfigurations, LinFrameResponseMode::Unused and invalid IDs, only warned. Only the
// first, valid response is applied and distributed.
TEST_F(Test_LinControllerTrivialSim, set_frame_response_ignores_invalid_requests)
{
    slave1.Init(MakeControllerConfig(LinControllerMode::Slave));

    LinFrameResponse response;
    response.frame = MakeFrame(17, LinChecksumModel::Enhanced, 4);
    response.responseMode = LinFrameResponseMode::TxUnconditional;

    // Only the first, valid configuration is distributed
    EXPECT_CALL(participant, SendMsg(&slave1, A<const LinFrameResponseUpdate&>())).Times(1);
    slave1.SetFrameResponse(response);

    // Reconfiguration of an already configured ID
    response.responseMode = LinFrameResponseMode::Rx;
    slave1.SetFrameResponse(response);

    // LinFrameResponseMode::Unused
    response.frame.id = 18;
    response.responseMode = LinFrameResponseMode::Unused;
    slave1.SetFrameResponse(response);

    // Invalid ID
    response.frame.id = 64;
    response.responseMode = LinFrameResponseMode::TxUnconditional;
    slave1.SetFrameResponse(response);

    // The local configuration is unchanged
    EXPECT_EQ(slave1.GetThisLinNode().responses.at(17).responseMode, LinFrameResponseMode::TxUnconditional);
    EXPECT_EQ(slave1.GetThisLinNode().responses.at(18).responseMode, LinFrameResponseMode::Unused);
}

// A response without a mode defaults to LinFrameResponseMode::Unused and is ignored like an unconfigured ID. As nothing
// was applied, the ID is still free: a later SetFrameResponse with a used mode on the same ID takes effect.
TEST_F(Test_LinControllerTrivialSim, set_frame_response_after_unused_takes_effect)
{
    slave1.Init(MakeControllerConfig(LinControllerMode::Slave));

    LinFrameResponse response;
    response.frame = MakeFrame(17, LinChecksumModel::Enhanced, 4);
    ASSERT_EQ(response.responseMode, LinFrameResponseMode::Unused);

    // The defaulted (Unused) mode, set implicitly and explicitly, is not distributed
    EXPECT_CALL(participant, SendMsg(&slave1, A<const LinFrameResponseUpdate&>())).Times(0);
    slave1.SetFrameResponse(response);
    response.responseMode = LinFrameResponseMode::Unused;
    slave1.SetFrameResponse(response);
    EXPECT_EQ(slave1.GetThisLinNode().responses.at(17).responseMode, LinFrameResponseMode::Unused);
    testing::Mock::VerifyAndClearExpectations(&participant);

    // Configuring a used mode on the same ID afterwards is applied and distributed
    response.responseMode = LinFrameResponseMode::Rx;
    LinFrameResponseUpdate expectedUpdate;
    expectedUpdate.frameResponses.push_back(response);
    EXPECT_CALL(participant, SendMsg(&slave1, expectedUpdate)).Times(1);
    slave1.SetFrameResponse(response);

    EXPECT_EQ(slave1.GetThisLinNode().responses.at(17).responseMode, LinFrameResponseMode::Rx);
}

// SendFrame with a slave response is ignored, only warned, if the master itself already transmits on that ID.
TEST_F(Test_LinControllerTrivialSim, send_frame_slave_response_with_master_tx_is_ignored)
{
    const LinFrame frame = MakeFrame(20, LinChecksumModel::Enhanced, 2, {1, 2, 0, 0, 0, 0, 0, 0});

    LinControllerConfig masterConfig = MakeControllerConfig(LinControllerMode::Master);
    LinFrameResponse masterResponse;
    masterResponse.frame = frame;
    masterResponse.responseMode = LinFrameResponseMode::TxUnconditional;
    masterConfig.frameResponses.push_back(masterResponse);
    master.Init(masterConfig);
    master.AddFrameStatusHandler(frameStatusHandler);

    // A slave also responds on the same ID
    LinControllerConfig slaveConfig = MakeControllerConfig(LinControllerMode::Slave);
    slaveConfig.frameResponses.push_back(masterResponse);
    master.ReceiveMsg(&slave1, ToWire(slaveConfig));

    EXPECT_CALL(participant, SendMsg(&master, A<const LinTransmission&>())).Times(0);
    EXPECT_CALL(callbacks, FrameStatusHandler(_, _, _)).Times(0);
    master.SendFrame(frame, LinFrameResponseType::SlaveResponse);
}

// GetSlaveConfiguration lists the IDs on which slaves transmit, and may only be called on a master.
TEST_F(Test_LinControllerTrivialSim, get_slave_configuration)
{
    master.Init(MakeControllerConfig(LinControllerMode::Master));
    slave1.Init(MakeControllerConfig(LinControllerMode::Slave));

    LinFrameResponse rxResponse;
    rxResponse.frame = MakeFrame(17, LinChecksumModel::Enhanced);
    rxResponse.responseMode = LinFrameResponseMode::Rx;
    LinFrameResponse txResponse;
    txResponse.frame = MakeFrame(19, LinChecksumModel::Classic);
    txResponse.responseMode = LinFrameResponseMode::TxUnconditional;

    LinControllerConfig slaveConfig = MakeControllerConfig(LinControllerMode::Slave);
    slaveConfig.frameResponses.push_back(rxResponse);
    slaveConfig.frameResponses.push_back(txResponse);
    master.ReceiveMsg(&slave2, ToWire(slaveConfig));

    EXPECT_THAT(master.GetSlaveConfiguration().respondingLinIds, ElementsAre(LinId{19}));
    EXPECT_THROW(slave1.GetSlaveConfiguration(), SilKit::StateError);
}

// Removed GoToSleep, Wakeup and SlaveConfiguration handlers are no longer called, and removing unknown handlers
// (including FrameStatus handlers) does not throw. The removal of FrameStatus handlers is covered by
// add_remove_handler.
TEST_F(Test_LinControllerTrivialSim, removed_handlers_are_not_called)
{
    master.Init(MakeControllerConfig(LinControllerMode::Master));
    slave1.Init(MakeControllerConfig(LinControllerMode::Slave));

    EXPECT_CALL(callbacks, GoToSleepHandler(_)).Times(0);
    EXPECT_CALL(callbacks, WakeupHandler(_)).Times(0);
    EXPECT_CALL(callbacks, LinSlaveConfigurationHandler(_)).Times(0);

    const auto goToSleepHandlerId = slave1.AddGoToSleepHandler(goToSleepHandler);
    slave1.RemoveGoToSleepHandler(goToSleepHandlerId);
    LinTransmission goToSleepTransmission;
    goToSleepTransmission.frame = GoToSleepFrame();
    goToSleepTransmission.status = LinFrameStatus::LIN_RX_OK;
    slave1.ReceiveMsg(&master, goToSleepTransmission);

    const auto wakeupHandlerId = master.AddWakeupHandler(wakeupHandler);
    master.RemoveWakeupHandler(wakeupHandlerId);
    master.ReceiveMsg(&slave1, LinWakeupPulse{});

    const auto slaveConfigurationHandlerId = master.AddLinSlaveConfigurationHandler(slaveConfigurationHandler);
    master.RemoveLinSlaveConfigurationHandler(slaveConfigurationHandlerId);
    master.ReceiveMsg(&slave2, ToWire(MakeControllerConfig(LinControllerMode::Slave)));

    const auto frameStatusHandlerId = master.AddFrameStatusHandler(frameStatusHandler);
    master.RemoveFrameStatusHandler(frameStatusHandlerId);

    // Removing unknown handlers only warns
    EXPECT_NO_THROW(master.RemoveFrameStatusHandler(frameStatusHandlerId));
    EXPECT_NO_THROW(slave1.RemoveGoToSleepHandler(goToSleepHandlerId));
    EXPECT_NO_THROW(master.RemoveWakeupHandler(wakeupHandlerId));
    EXPECT_NO_THROW(master.RemoveLinSlaveConfigurationHandler(slaveConfigurationHandlerId));
}

// A removed FrameHeader handler of a dynamic controller is no longer called, and removing it again does not
// throw.
TEST_F(Test_LinControllerTrivialSim, removed_frame_header_handler_is_not_called)
{
    SilKit::Experimental::Services::Lin::LinControllerDynamicConfig config{};
    config.controllerMode = LinControllerMode::Slave;
    slave1.InitDynamic(config);

    int numHeaderEvents = 0;
    const auto handlerId = slave1.AddFrameHeaderHandler(
        [&numHeaderEvents](ILinController*, const SilKit::Experimental::Services::Lin::LinFrameHeaderEvent&) {
        ++numHeaderEvents;
    });

    slave1.ReceiveMsg(&master, LinSendFrameHeaderRequest{35s, 17});
    EXPECT_EQ(numHeaderEvents, 1);

    slave1.RemoveFrameHeaderHandler(handlerId);
    slave1.ReceiveMsg(&master, LinSendFrameHeaderRequest{35s, 17});
    EXPECT_EQ(numHeaderEvents, 1);

    EXPECT_NO_THROW(slave1.RemoveFrameHeaderHandler(handlerId));
}

// SendDynamicResponse throws a StateError if the controller was not initialized using InitDynamic, including when it
// was not initialized at all.
TEST_F(Test_LinControllerTrivialSim, send_dynamic_response_throws_if_not_dynamic)
{
    const auto frame = MakeFrame(17, LinChecksumModel::Enhanced, 4);

    EXPECT_THROW(master.SendDynamicResponse(frame), SilKit::StateError);

    master.Init(MakeControllerConfig(LinControllerMode::Master));
    EXPECT_THROW(master.SendDynamicResponse(frame), SilKit::StateError);
}

// Master-only methods throw a StateError on a slave, and methods that are not available in dynamic response mode throw
// a StateError after InitDynamic, as documented in ILinController.
TEST_F(Test_LinControllerTrivialSim, throws_state_error_if_not_master_or_dynamic)
{
    slave1.Init(MakeControllerConfig(LinControllerMode::Slave));
    EXPECT_THROW(slave1.SendFrame(MakeFrame(17), LinFrameResponseType::MasterResponse), SilKit::StateError);
    EXPECT_THROW(slave1.SendFrameHeader(17), SilKit::StateError);
    EXPECT_THROW(slave1.GoToSleep(), SilKit::StateError);

    SilKit::Experimental::Services::Lin::LinControllerDynamicConfig config{};
    config.controllerMode = LinControllerMode::Master;
    master.InitDynamic(config);
    EXPECT_THROW(master.SendFrame(MakeFrame(17), LinFrameResponseType::MasterResponse), SilKit::StateError);
    EXPECT_THROW(master.UpdateTxBuffer(MakeFrame(17)), SilKit::StateError);
    EXPECT_THROW(master.SetFrameResponse({}), SilKit::StateError);
}

////////////
// Tracing
////////////

TEST_F(Test_LinControllerTrivialSim, DISABLED_send_with_tracing)
{
    const auto now = 0x0815ns;
    ON_CALL(participant.mockTimeProvider, Now()).WillByDefault(testing::Return(now));

    master.AddSink(&traceSink, SilKit::Config::NetworkType::LIN);

    LinControllerConfig config = MakeControllerConfig(LinControllerMode::Master);
    master.Init(config);
    LinFrame frame = MakeFrame(17, LinChecksumModel::Enhanced);

    EXPECT_CALL(participant.mockTimeProvider, Now()).Times(1);
    EXPECT_CALL(traceSink, Trace(SilKit::Services::TransmitDirection::TX, master.GetServiceDescriptor(), now, frame))
        .Times(1);

    master.SendFrame(frame, LinFrameResponseType::MasterResponse);
}

} // anonymous namespace
