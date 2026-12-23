#pragma once

#include "PCH.h"

// SNSextras in SKSE Menu Framework's menu (when that mod is installed): a button that opens the SNSextras page, and
// the same settings as the page's own tabs, saved at once. kDataLoaded, after Page::Init.
namespace Menu
{
    void Register();
    bool WindowOpen();   // a SKSE Menu Framework window that blocks input is open (false without that mod)
}
