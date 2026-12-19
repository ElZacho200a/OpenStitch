// SPDX-License-Identifier: Apache-2.0
#include "openstitch/machine_transfer/transfer_state.hpp"

namespace openstitch::machine_transfer {

std::string_view to_string(TransferState state) {
    switch (state) {
    case TransferState::Unconfigured:
        return "unconfigured";
    case TransferState::Searching:
        return "searching";
    case TransferState::Available:
        return "available";
    case TransferState::Transferring:
        return "transferring";
    case TransferState::AwaitingReceipt:
        return "awaiting_receipt";
    case TransferState::Confirmed:
        return "confirmed";
    case TransferState::OutcomeUnknown:
        return "outcome_unknown";
    case TransferState::Failed:
        return "failed";
    }
    return "invalid";
}

Result<TransferState> next_state(TransferState state, TransferEvent event) {
    using S = TransferState;
    using E = TransferEvent;
    switch (state) {
    case S::Unconfigured:
        if (event == E::ConfigureMachine)
            return S::Available;
        if (event == E::StartSearch)
            return S::Searching;
        break;
    case S::Searching:
        if (event == E::MachineFound)
            return S::Available;
        if (event == E::SearchTimedOut)
            return S::Failed;
        break;
    case S::Available:
    case S::Confirmed:
        if (event == E::StartUpload)
            return S::Transferring;
        if (event == E::ConfigureMachine)
            return S::Available;
        if (event == E::Reset)
            return S::Unconfigured;
        break;
    case S::Transferring:
        if (event == E::BytesWritten)
            return S::AwaitingReceipt;
        if (event == E::ConnectFailed)
            return S::Failed;
        if (event == E::ConnectionLost)
            return S::OutcomeUnknown;
        break;
    case S::AwaitingReceipt:
        if (event == E::ReceiptReceived)
            return S::Confirmed;
        if (event == E::ReceiptTimeout)
            return S::OutcomeUnknown;
        if (event == E::ConnectionLost)
            return S::OutcomeUnknown;
        break;
    case S::OutcomeUnknown:
        if (event == E::ReceiptReceived)
            return S::Confirmed;
        if (event == E::OperatorAcknowledgeUnknown)
            return S::Available;
        break;
    case S::Failed:
        if (event == E::StartSearch)
            return S::Searching;
        if (event == E::ConfigureMachine)
            return S::Available;
        if (event == E::Reset)
            return S::Unconfigured;
        break;
    }
    return fail(ErrorCategory::OperationImpossible,
                "Transition d'envoi impossible depuis l'état « " + std::string(to_string(state)) +
                    " »",
                "event=" + std::to_string(static_cast<int>(event)));
}

bool may_retry_automatically(TransferState state) {
    return state != TransferState::OutcomeUnknown && state != TransferState::AwaitingReceipt &&
           state != TransferState::Transferring;
}

} // namespace openstitch::machine_transfer
