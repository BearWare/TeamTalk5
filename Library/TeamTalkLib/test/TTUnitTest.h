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

#if !defined(TTUNITTEST_H)
#define TTUNITTEST_H

#include <ace/OS.h> // BOOL, UINT32, etc needed on Windows
#include <TeamTalk.h>

#include "TeamTalkDefs.h"
#include "mystd/MyStd.h"

#include <functional>
#include <memory>
#include <string>

constexpr auto DEFWAIT = 5000;

constexpr auto SOUNDDEVICEID_DEFAULT = -1;
constexpr auto SOUNDDEVICEID_IGNORE = -2;

/* Known bugs */
constexpr bool TEAMTALK_KNOWN_BUGS = false;

extern std::string g_server_ipaddr;
extern const bool GITHUBSKIP;

enum SoundMode
{
    DEFAULT                 = 0x0,
    DUPLEX                  = 0x1,
    SHARED_INPUT            = 0x2,
    SHARED_OUTPUT           = 0x4,
    SHARED_INPUT_OUTPUT     = 0x8,
};

constexpr auto USER_DEFAULT_USERNAME = TTEXT("guest");
constexpr auto USER_DEFAULT_PASSWORD = TTEXT("guest");
constexpr auto USER_ADMIN_USERNAME = TTEXT("admin");
constexpr auto USER_ADMIN_PASSWORD = TTEXT("admin");

bool InitSound(TTInstance* ttClient, SoundMode mode = DEFAULT, INT32 indev = SOUNDDEVICEID_DEFAULT, INT32 outdev = SOUNDDEVICEID_DEFAULT);
bool GetSoundDevices(SoundDevice& insnddev, SoundDevice& outsnddev, INT32 indev = SOUNDDEVICEID_DEFAULT, INT32 outdev = SOUNDDEVICEID_DEFAULT);
bool Connect(TTInstance* ttClient, INT32 tcpport = DEFAULT_TCPPORT, INT32 udpport = DEFAULT_TCPPORT, TTBOOL encrypted = FALSE);
bool Connect(TTInstance* ttClient, const TTCHAR* hostname, INT32 tcpport = DEFAULT_TCPPORT, INT32 udpport = DEFAULT_TCPPORT, TTBOOL encrypted = FALSE);
bool Login(TTInstance* ttClient, const TTCHAR nickname[TT_STRLEN], const TTCHAR* username = USER_DEFAULT_USERNAME, const TTCHAR* passwd = USER_DEFAULT_PASSWORD);
bool JoinRoot(TTInstance* ttClient);
AudioCodec MakeDefaultAudioCodec(Codec codec);
Channel MakeChannel(TTInstance* ttClient, const TTCHAR* name, int parentid, const AudioCodec& codec);
bool WaitForEvent(TTInstance* ttClient, ClientEvent ttevent, std::function<bool(TTMessage)> pred, TTMessage* outmsg = nullptr, int timeout = DEFWAIT);
bool WaitForEvent(TTInstance* ttClient, ClientEvent ttevent, TTMessage& outmsg, int timeout = DEFWAIT);
bool WaitForEvent(TTInstance* ttClient, ClientEvent ttevent, int timeout = DEFWAIT);
bool WaitForCmdSuccess(TTInstance* ttClient, int cmdid, TTMessage* outmsg = nullptr, int timeout = DEFWAIT);
bool WaitForCmdComplete(TTInstance* ttClient, int cmdid, TTMessage* outmsg = nullptr, int timeout = DEFWAIT);

struct TTInst
{
    TTInst(const TTInst&) = delete;
    void operator=(const TTInst&) = delete;

    TTInstance* ttInst;
    TTInst(TTInstance* ttClient) : ttInst(ttClient) {}
    ~TTInst() { TT_CloseTeamTalk(ttInst); }
};

class TTInstPtr : public std::shared_ptr<TTInst>
{
public:
    TTInstPtr() = default;
    TTInstPtr(TTInstance* ttClient) { reset(new TTInst(ttClient)); }
    operator TTInstance*() { return get()->ttInst; }
};

TTInstPtr InitTeamTalk();

class ABPtr
{
private:
    TTInstance* m_inst = nullptr;
    AudioBlock* m_ab = nullptr;
    ABPtr(const ABPtr&) = delete;
    void operator=(const ABPtr&) = delete;
public:
    ABPtr(TTInstance* inst, AudioBlock* ab) : m_inst(inst), m_ab(ab) {}
    ~ABPtr() { if ((m_inst != nullptr) && (m_ab != nullptr)) TT_ReleaseUserAudioBlock(m_inst, m_ab); }
    operator AudioBlock*() { return m_ab; }
    AudioBlock* operator->() const { return m_ab; }
    operator bool() const { return m_ab != nullptr; }
};

#endif
