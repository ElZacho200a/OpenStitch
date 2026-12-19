// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <string_view>

#include "openstitch/core/error.hpp"

namespace openstitch::machine_transfer {

// Modèle d'état d'un envoi de DST vers une brodeuse sur le réseau local (NET-WIFI-01).
// Pur : aucun socket, aucun Qt. Le transport réel branche ses événements ici.
//
// Invariants (voir tests) :
//  - « octets envoyés » ≠ « motif accepté » : seul ReceiptReceived mène à Confirmed ;
//  - une écriture interrompue ne se traduit jamais par Failed : l'issue est inconnue
//    (OutcomeUnknown), et aucune nouvelle écriture ne part sans acquittement de l'opérateur ;
//  - Confirmed n'est atteint que depuis AwaitingReceipt ou OutcomeUnknown.
enum class TransferState {
    Unconfigured,    // aucune machine choisie
    Searching,       // découverte LAN en cours
    Available,       // machine choisie, prête à recevoir
    Transferring,    // connexion + écriture en cours
    AwaitingReceipt, // octets envoyés, accusé de réception attendu
    Confirmed,       // réception confirmée par la machine
    OutcomeUnknown,  // écriture interrompue ou accusé absent : ne pas réessayer seul
    Failed,          // échec avant toute écriture (rien n'a été envoyé)
};

enum class TransferEvent {
    ConfigureMachine,           // IP ou identité saisie à la main
    StartSearch,                // lancer la découverte
    MachineFound,               // une machine répond
    SearchTimedOut,             // rien trouvé
    StartUpload,                // envoyer un DST
    ConnectFailed,              // connexion refusée avant écriture
    BytesWritten,               // tous les octets ont été écrits
    ConnectionLost,             // coupure pendant l'écriture ou l'attente d'accusé
    ReceiptReceived,            // accusé de réception / motif vérifié sur la machine
    ReceiptTimeout,             // pas d'accusé dans le délai
    OperatorAcknowledgeUnknown, // l'opérateur accepte l'issue inconnue (ex. vérifié à l'écran)
    Reset,                      // retour à l'état de départ de la machine choisie
};

[[nodiscard]] std::string_view to_string(TransferState state);

// Transition pure. Erreur `OperationImpossible` si l'événement n'est pas permis dans cet état.
[[nodiscard]] Result<TransferState> next_state(TransferState state, TransferEvent event);

// Vrai seulement si le système peut relancer l'envoi sans intervention humaine.
// Faux pour OutcomeUnknown : une réécriture aveugle risquerait une duplication silencieuse.
[[nodiscard]] bool may_retry_automatically(TransferState state);

} // namespace openstitch::machine_transfer
