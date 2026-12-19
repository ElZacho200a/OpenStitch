// SPDX-License-Identifier: Apache-2.0
#include <catch2/catch_test_macros.hpp>

#include "openstitch/machine_transfer/transfer_state.hpp"

using namespace openstitch;
using namespace openstitch::machine_transfer;

namespace {

TransferState step(TransferState s, TransferEvent e) {
    auto next = next_state(s, e);
    REQUIRE(next.has_value());
    return *next;
}

} // namespace

TEST_CASE("machine transfer: chemin nominal jusqu'a la reception confirmee") {
    auto s = TransferState::Unconfigured;
    s = step(s, TransferEvent::ConfigureMachine);
    REQUIRE(s == TransferState::Available);
    s = step(s, TransferEvent::StartUpload);
    REQUIRE(s == TransferState::Transferring);
    s = step(s, TransferEvent::BytesWritten);
    REQUIRE(s == TransferState::AwaitingReceipt);
    s = step(s, TransferEvent::ReceiptReceived);
    REQUIRE(s == TransferState::Confirmed);
}

TEST_CASE("machine transfer: des octets envoyes ne valent pas reception") {
    const auto awaiting = step(step(TransferState::Available, TransferEvent::StartUpload),
                               TransferEvent::BytesWritten);
    REQUIRE(awaiting == TransferState::AwaitingReceipt);
    REQUIRE_FALSE(next_state(awaiting, TransferEvent::BytesWritten).has_value());
    REQUIRE(step(awaiting, TransferEvent::ReceiptTimeout) == TransferState::OutcomeUnknown);
}

TEST_CASE(
    "machine transfer: coupure pendant l'ecriture donne une issue inconnue, jamais un echec") {
    const auto transferring = step(TransferState::Available, TransferEvent::StartUpload);
    const auto after_loss = step(transferring, TransferEvent::ConnectionLost);
    REQUIRE(after_loss == TransferState::OutcomeUnknown);
    REQUIRE_FALSE(may_retry_automatically(after_loss));
}

TEST_CASE("machine transfer: echec de connexion avant ecriture reste un echec reessayable") {
    const auto failed = step(step(TransferState::Available, TransferEvent::StartUpload),
                             TransferEvent::ConnectFailed);
    REQUIRE(failed == TransferState::Failed);
    REQUIRE(may_retry_automatically(failed));
}

TEST_CASE("machine transfer: issue inconnue exige un acquittement de l'operateur") {
    const auto unknown = TransferState::OutcomeUnknown;
    REQUIRE_FALSE(next_state(unknown, TransferEvent::StartUpload).has_value());
    REQUIRE(step(unknown, TransferEvent::OperatorAcknowledgeUnknown) == TransferState::Available);
    REQUIRE(step(unknown, TransferEvent::ReceiptReceived) == TransferState::Confirmed);
}

TEST_CASE("machine transfer: Confirmed seulement depuis AwaitingReceipt ou OutcomeUnknown") {
    for (auto s :
         {TransferState::Unconfigured, TransferState::Searching, TransferState::Available,
          TransferState::Transferring, TransferState::AwaitingReceipt,
          TransferState::OutcomeUnknown, TransferState::Confirmed, TransferState::Failed}) {
        const auto r = next_state(s, TransferEvent::ReceiptReceived);
        const bool allowed =
            s == TransferState::AwaitingReceipt || s == TransferState::OutcomeUnknown;
        REQUIRE(r.has_value() == allowed);
        if (r) {
            REQUIRE(*r == TransferState::Confirmed);
        }
    }
}

TEST_CASE("machine transfer: decouverte sans machine trouvee mene a Failed") {
    const auto searching = step(TransferState::Unconfigured, TransferEvent::StartSearch);
    REQUIRE(step(searching, TransferEvent::SearchTimedOut) == TransferState::Failed);
    REQUIRE(step(searching, TransferEvent::MachineFound) == TransferState::Available);
}

TEST_CASE("machine transfer: retour arriere et nouveau fichier depuis Confirmed") {
    const auto confirmed = TransferState::Confirmed;
    REQUIRE(step(confirmed, TransferEvent::StartUpload) == TransferState::Transferring);
    REQUIRE(step(confirmed, TransferEvent::Reset) == TransferState::Unconfigured);
}

TEST_CASE("machine transfer: noms d'etats stables pour journaux et rapports") {
    REQUIRE(to_string(TransferState::OutcomeUnknown) == "outcome_unknown");
    REQUIRE(to_string(TransferState::AwaitingReceipt) == "awaiting_receipt");
    REQUIRE(to_string(TransferState::Confirmed) == "confirmed");
}
