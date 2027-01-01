/*
 * Copyright (c) 2005-2018, BearWare.dk
 * 
 * Contact Information:
 *
 * Bjoern D. Rasmussen
 * Kirketoften 5
 * DK-8260 Viby J
 * Denmark
 * Email: contact@bearware.dk
 * Phone: +45 20 20 54 59
 * Web: http://www.bearware.dk
 *
 * This source code is part of the TeamTalk SDK owned by
 * BearWare.dk. Use of this file, or its compiled unit, requires a
 * TeamTalk SDK License Key issued by BearWare.dk.
 *
 * The TeamTalk SDK License Agreement along with its Terms and
 * Conditions are outlined in the file License.txt included with the
 * TeamTalk SDK distribution.
 *
 */

#pragma once

#include "mystd/MyStd.h"

#if defined(WIN32)
#include <winsock2.h> // NOLINT(misc-include-cleaner)
#endif
#include <Windows.h> // NOLINT(misc-include-cleaner)

#include <set>
#include <vector>

class HotKeyListener
{
public:
    virtual ~HotKeyListener() = default;
    virtual void OnHotKeyActive(int hotkeyid) = 0;
    virtual void OnHotKeyInactive(int hotkeyid) = 0;
    virtual void OnKeyDown(UINT nVK) = 0;
    virtual void OnKeyUp(UINT nVK) = 0;
};

struct HotKeyHook
{
    int hotkeyid{0};
    intset_t keys;
    bool active{false};
    HotKeyListener* listener{nullptr};
    HotKeyHook() { }
};

class HotKey
{
private:
    HotKey();
    ~HotKey();

public:
    static HotKey* Instance();

    void RegisterHotKey(const HotKeyHook& hotkey);
    void UnregisterHotKey(HotKeyListener* listener, int hotkeyid);

    void KeyToggle(UINT vkcode, BOOL keydown);

    int IsHotKeyActive(HotKeyListener* listener, int hotkeyid);

    void AddKeyTester(HotKeyListener* listener);
    void RemoveKeyTester(HotKeyListener* listener);

    void ClearAll(HotKeyListener* listener);

    BOOL HotKeyExists(HotKeyListener* listener, int hotkeyid);

private:
    intset_t m_ActiveKeys;
    using hotkeys_t = std::vector< HotKeyHook >;
    hotkeys_t m_hotkeys;
    using keytesters_t = std::set<HotKeyListener*>;
    keytesters_t m_keyTesters;
};

BOOL InstallHook(HINSTANCE hInstance, BOOL bLLMouseHook);
void RemoveHook();

#define HOTKEY HotKey::Instance()
