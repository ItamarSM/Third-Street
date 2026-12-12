#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "core/state/events.h"

namespace poker::storage {

// One row of the `events` table (without hand_id and idx). Column use by event type:
//
//   type        seat           seat2           amount        cards       text
//   PostBlind   seat           -               amount        -           -
//   Ante        seat           -               amount        -           -
//   Straddle    seat           -               amount        -           -
//   DealHero    -              -               -             "AhKd"      -
//   Fold, Check, Call, AllIn, StandUp, SetButton:  seat only
//   Bet, Raise  seat           -               total ("to")  -           -
//   Board       -              -               -             "QhJd3c"    -
//   Showdown    seat           -               -             "AsKs"      -
//   AwardPot    pot index      -               -             -           winners "0,2"
//   SitDown     seat           -               stack         -           player name
//   SetBlinds   big blind      small blind     -             -           -
//               (seat2 NULL = dead small blind)
//   MoveSeat    from           to              -             -           -
//   Rebuy       seat           -               amount        -           -
//   AddOn       seat           -               amount        -           -
//   PostDead    seat           -               amount        -           -
//   SitOut      seat only
//   SitIn       seat           -               -             -           "wait" or NULL
struct EventRow {
    std::string type;
    std::optional<std::int64_t> seat;
    std::optional<std::int64_t> seat2;
    std::optional<std::int64_t> amount;
    std::optional<std::string> cards;
    std::optional<std::string> text;
    friend bool operator==(const EventRow&, const EventRow&) = default;
};

EventRow encodeEvent(const Event& event);

// Throws StorageError naming what is wrong if the row is not a valid event.
Event decodeEvent(const EventRow& row);

}  // namespace poker::storage
