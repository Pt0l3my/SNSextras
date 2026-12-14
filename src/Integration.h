#pragma once

#include "PCH.h"

namespace Integration
{
    // kDataLoaded: find SkyrimNet, detect OStimNet and DeD, register snod_state and the stand-in decorators.
    void OnDataLoaded();
    // kPostLoadGame / kNewGame: late OStimNet check, read DeD's MCM toggles, show the load notice.
    void OnGameLoaded();
}
