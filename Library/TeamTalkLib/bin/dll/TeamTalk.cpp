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

#include <ace/OS.h> // NOLINT(llvm-include-order) Windows needs Windows.h
#include <TeamTalk.h>

#include "Convert.h"
#include "TTClientMsg.h"
#include "avstream/MediaStreamer.h"
#include "avstream/SoundLoopback.h"
#include "avstream/SoundSystem.h"
#include "avstream/SpeexPreprocess.h"
#include "avstream/VideoCapture.h"
#include "codec/MediaUtil.h"
#include "codec/WaveFile.h"
#include "license/Trial.h"
#include "teamtalk/Channel.h"
#include "teamtalk/Commands.h"
#include "teamtalk/Common.h"
#include "teamtalk/DesktopSession.h"
#include "teamtalk/TTAssert.h"
#include "teamtalk/client/AudioContainer.h"
#include "teamtalk/client/Client.h"
#include "teamtalk/client/ClientChannel.h"
#include "teamtalk/client/ClientNode.h"
#include "teamtalk/client/ClientNodeBase.h"
#include "teamtalk/client/ClientUser.h"
#include "teamtalk/client/DesktopShare.h"

#include <ace/Init_ACE.h>

#if defined(WIN32)
#include "win32/AudioDeviceNotify.h"
#include "win32/HotKey.h"
#include "win32/Mixer.h"
#include "win32/WinFirewall.h"


static HINSTANCE hInstance = nullptr;

#elif defined(__APPLE__)
#include <TargetConditionals.h>

#endif

#if defined(ENABLE_MINIDUMP)
#include <win32/mdump.h>
#endif

#if defined(ENABLE_MEDIAFOUNDATION)
#include <mfapi.h>
#endif

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <queue>
#include <system_error>
#include <utility>


#ifdef NDEBUG
#pragma message("Compiling TeamTalk version " TEAMTALK_VERSION " = " TEAMTALK_VERSION)
#endif

using teamtalk::files_t;
using teamtalk::BMPPalette;
using teamtalk::ClientNode;
using teamtalk::clientchannel_t;
using teamtalk::ClientChannel;
using teamtalk::clientuser_t;
using teamtalk::DesktopViewer;
using teamtalk::desktop_viewer_t;
using teamtalk::SoundProperties;
using namespace vidcap;
using namespace std;
using namespace std::placeholders;

using clientnode_t = std::shared_ptr<ClientNode>;

extern tstring g_lpszRegName;
extern tstring g_lpszRegKey;
extern bool g_LicenseValid;

struct ClientInstance
{
    std::unique_ptr<TTMsgQueue> eventhandler;
    clientnode_t clientnode;
    std::mutex mutex_video;
    using video_frames_t = std::map<VideoFrame*, std::unique_ptr<MsgBlock>>;
    video_frames_t video_frames;

    VideoFrame* PushVideoFrame(std::unique_ptr<MsgBlock> mb)
    {
        auto vid_frame = std::make_unique<VideoFrame>();
        std::scoped_lock const g(mutex_video);
        video_frames[vid_frame.get()] = std::move(mb);
        return vid_frame.release(); // NOLINT(bugprone-unused-return-value)
    }
    bool RemoveVideoFrame(VideoFrame* vid_frame)
    {
        std::scoped_lock const g(mutex_video);
        auto const ii = video_frames.find(vid_frame);
        TTASSERT(ii != video_frames.end());
        if(ii != video_frames.end())
        {
            delete ii->first;
            video_frames.erase(ii);
            return true;
        }
        return false;
    }

    std::mutex mutex_desktop;
    using desktopwindows_t = std::map<DesktopWindow*, std::unique_ptr<MsgBlock>>;
    desktopwindows_t desktop_windows;
    DesktopWindow* PushDesktopWindow(int buf_size)
    {
        auto mb = std::make_unique<MsgBlock>(sizeof(DesktopWindow) + buf_size);
        auto* wnd_frame = reinterpret_cast<DesktopWindow*>(mb->RdPtr());
        wnd_frame->frameBuffer = mb->RdPtr() + sizeof(DesktopWindow);
        wnd_frame->nFrameBufferSize = buf_size;

        std::scoped_lock const g(mutex_desktop);
        desktop_windows[wnd_frame] = std::move(mb);
        return wnd_frame;
    }

    bool RemoveDesktopWindow(DesktopWindow* desktop_wnd)
    {
        std::scoped_lock const g(mutex_desktop);
        auto const ii = desktop_windows.find(desktop_wnd);
        if(ii != desktop_windows.end())
        {
            desktop_windows.erase(ii);
            return true;
        }
        return false;
    }

    std::mutex mutex_audblocks;
    using audio_blocks_t = std::map<AudioBlock*, std::unique_ptr<MsgBlock>>;
    audio_blocks_t audio_blocks;

    AudioBlock* PushAudioBlock(std::unique_ptr<MsgBlock> mb)
    {
        auto audblock = std::make_unique<AudioBlock>();
        std::scoped_lock const g(mutex_audblocks);
        audio_blocks[audblock.get()] = std::move(mb);
        return audblock.release(); // NOLINT(bugprone-unused-return-value)
    }

    bool RemoveAudioBlock(AudioBlock* audblock)
    {
        std::scoped_lock const g(mutex_audblocks);
        auto const ii = audio_blocks.find(audblock);
        TTASSERT(ii != audio_blocks.end());
        if(ii != audio_blocks.end())
        {
            delete ii->first;
            audio_blocks.erase(ii);
            return true;
        }
        return false;
    }

    explicit ClientInstance(std::unique_ptr<TTMsgQueue> eh) : eventhandler(std::move(eh))
    {
        MYTRACE(TTEXT("ClientInstance() - %p\n"), this);

#if defined(ENABLE_MEDIAFOUNDATION)
        static class MFInit {
        public:
            MFInit()
            {
                HRESULT hr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
                assert(SUCCEEDED(hr));
            }
            ~MFInit()
            {
                //HRESULT hr = MFShutdown();
                //assert(SUCCEEDED(hr));
            }
        } mfinit;
#endif
        
        clientnode = std::make_shared<ClientNode>(Utf8ToUnicode(TEAMTALK_VERSION), eventhandler.get());

#if defined(WIN32)
        RegisterAudioDeviceChange(eventhandler.get(), [capture0 = eventhandler.get()](auto && PH1, auto && PH2, auto && PH3) { capture0->AudioDeviceChange(std::forward<decltype(PH1)>(PH1), std::forward<decltype(PH2)>(PH2), std::forward<decltype(PH3)>(PH3)); }, true);
#endif
        
#if defined(ENABLE_MINIDUMP)
        static MiniDumper mdump(TTEXT("TeamTalk5.dll"));
#endif

#if !defined(WIN32)
        //avoid SIGPIPE
        static ACE_Sig_Action no_sigpipe(static_cast<ACE_SignalHandler>(SIG_IGN));
        static ACE_Sig_Action original_action;
        no_sigpipe.register_action(SIGPIPE, &original_action);
#endif
    }

    ~ClientInstance()
    {
        MYTRACE_COND(!video_frames.empty(),
                     TTEXT("ERROR: Leaking %d VideoFrame structs\n"), static_cast<int>(video_frames.size()));
        MYTRACE_COND(!desktop_windows.empty(),
                     TTEXT("ERROR: Leaking %d DesktopWindow structs\n"), static_cast<int>(desktop_windows.size()));
        MYTRACE_COND(!audio_blocks.empty(),
                     TTEXT("ERROR: Leaking %d AudioBlock structs\n"), static_cast<int>(audio_blocks.size()));

#if defined(WIN32)
        auto *eh = eventhandler.get();
        RegisterAudioDeviceChange(eh, [eh](auto && PH1, auto && PH2, auto && PH3) { eh->AudioDeviceChange(std::forward<decltype(PH1)>(PH1), std::forward<decltype(PH2)>(PH2), std::forward<decltype(PH3)>(PH3)); }, false);
#endif
        MYTRACE(TTEXT("~ClientInstance() - %p\n"), this);
    }
};

using clientinst_t = std::shared_ptr< ClientInstance >;
using clients_t = std::vector< clientinst_t >;

static clients_t clients;
static std::mutex clients_mutex;

using soundloops_t = std::set< std::shared_ptr<SoundLoopback> >;
static std::mutex soundloops_mutex;
static soundloops_t soundloops;

#if defined(WIN32)
static BOOL APIENTRY DllMain(HANDLE hModule,
                      DWORD  ul_reason_for_call,
                      VOID*  /*lpReserved*/)
{
    int ret = 0;
    switch (ul_reason_for_call)
    {
    case DLL_PROCESS_ATTACH:
        {
            hInstance = reinterpret_cast<HINSTANCE>(hModule);
            ret = ACE::init();
            TTASSERT(ret >= 0);
            break;
        }
    case DLL_THREAD_ATTACH:
        {
            break;
        }
    case DLL_THREAD_DETACH:
        {
            break;
        }
    case DLL_PROCESS_DETACH:
        {
            ret = ACE::fini();
            TTASSERT(ret>=0);
            break;
        }
    }
    return TRUE;
}

static void HotkeyUsage(int num)
{
    static int HOTKEY_USAGE_COUNT = 0;

    if(HOTKEY_USAGE_COUNT == 0 && num>0)
    {
        //install the hotkey hook
        BOOL bMouseHook = InstallHook(hInstance, TRUE);
        TTASSERT(bMouseHook);
    }

    if(HOTKEY_USAGE_COUNT == 1 && num<0)
    {
        //remove key hook
        RemoveHook();
    }
    if(HOTKEY_USAGE_COUNT>=0)
        HOTKEY_USAGE_COUNT += num;
    TTASSERT(HOTKEY_USAGE_COUNT>=0);
}
#else
__attribute__((constructor))
static void tt_lib_init()
{
    int ret = ACE::init();
    TTASSERT(ret >= 0);
}

__attribute__((destructor))
static void tt_lib_fini()
{
    int ret = ACE::fini();
    TTASSERT(ret >= 0);
}
#endif

static clientinst_t GetClient(TTInstance* pInstance)
{
    std::scoped_lock const g(clients_mutex);

    for (auto c : clients)
    {
        if (c.get() == pInstance)
            return c;
    }

    MYTRACE(TTEXT("TTInstance %p not found.\n"), pInstance);
    return {};
}

static clientnode_t GET_CLIENTNODE(TTInstance* pInstance)
{
    auto c = GetClient(pInstance);
    if (c)
        return c->clientnode;
    return {};
}

//get ClientNode instance, lock mutex, return if not found
#define GET_CLIENTNODE_RET(pClientNode, pInstance, ret)     \
    pClientNode = GET_CLIENTNODE(pInstance);                \
    if(!(pClientNode))return ret;                             \
    GUARD_REACTOR(pClientNode)


TEAMTALKDLL_API const TTCHAR* TT_GetVersion(void)
{
    static const tstring version = Utf8ToUnicode(TEAMTALK_VERSION);
    return version.c_str();
}

#if defined(WIN32)
TEAMTALKDLL_API TTInstance* TT_InitTeamTalk(IN HWND hWnd, IN UINT32 uMsg)
{
    clientinst_t inst = std::make_shared<ClientInstance>(std::make_unique<TTMsgQueue>(hWnd, uMsg));

    LicenseCheck();

    std::scoped_lock g(clients_mutex);
    clients.push_back(inst);

    return inst.get();
}

TEAMTALKDLL_API TTBOOL TT_SwapTeamTalkHWND(IN TTInstance* lpTTInstance,
                                           IN HWND hWnd)
{
    auto inst = GetClient(lpTTInstance);
    if(!inst)
        return FALSE;
    
    inst->eventhandler->SetHWND(hWnd);
    return TRUE;
}
#endif

TEAMTALKDLL_API TTInstance* TT_InitTeamTalkPoll(void)
{
    clientinst_t const inst = std::make_shared<ClientInstance>(std::make_unique<TTMsgQueue>());

    LicenseCheck();

    std::scoped_lock const g(clients_mutex);
    clients.push_back(inst);

    return inst.get();
}

TEAMTALKDLL_API TTBOOL TT_CloseTeamTalk(IN TTInstance* lpTTInstance)
{
    auto inst = GetClient(lpTTInstance);
    if(!inst)
        return FALSE;

    int const ret = 0;

#if defined(WIN32)
    //make sure hotkey doesn't call us anymore
    HOTKEY->ClearAll(inst->eventhandler.get());
#endif

    //validate instance
    {
        clientnode_t clientnode;
        GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    }

    TTASSERT(ret>=0);

    std::scoped_lock const g(clients_mutex);
    auto c = std::ranges::find(clients, inst);
    if (c != clients.end())
        clients.erase(c);

    return TRUE;
}

TEAMTALKDLL_API TTBOOL TT_GetDefaultSoundDevices(OUT INT32* lpnInputDeviceID, 
                                                 OUT INT32* lpnOutputDeviceID)
{
    int input = 0;
    int output = 0;
    if(soundsystem::GetInstance()->GetDefaultDevices(input, output))
    {
        if(lpnInputDeviceID != nullptr)
            *lpnInputDeviceID = input;

        if(lpnOutputDeviceID != nullptr)
            *lpnOutputDeviceID = output;

        return TRUE;
    }

    return FALSE;
}

TEAMTALKDLL_API TTBOOL TT_GetDefaultSoundDevicesEx(IN SoundSystem nSndSystem, 
                                                   OUT INT32* lpnInputDeviceID, 
                                                   OUT INT32* lpnOutputDeviceID)
{
    int input = 0;
    int output = 0;
    if(soundsystem::GetInstance()->GetDefaultDevices(static_cast<soundsystem::SoundAPI>(nSndSystem), input, output))
    {
        if(lpnInputDeviceID != nullptr)
            *lpnInputDeviceID = input;

        if(lpnOutputDeviceID != nullptr)
            *lpnOutputDeviceID = output;

        return TRUE;
    }

    return FALSE;
}


TEAMTALKDLL_API TTBOOL TT_GetSoundDevices(IN OUT SoundDevice* pSoundDevices,
                                          IN OUT INT32* lpnHowMany)
{
    if(lpnHowMany == nullptr)
        return FALSE;

    std::vector< soundsystem::DeviceInfo > devices;
    soundsystem::GetInstance()->GetSoundDevices(devices);
    if(pSoundDevices == nullptr)
    {
        *lpnHowMany = static_cast<INT32>(devices.size());
        return TRUE;
    }

    size_t const lessDevs = static_cast<size_t>(*lpnHowMany) < devices.size()?*lpnHowMany:devices.size();

    for(size_t i=0;i<lessDevs;i++)
    {
        tstrsncpy(pSoundDevices[i].szDeviceName, 
                        devices[i].devicename.c_str(), 
                        TT_STRLEN);
        pSoundDevices[i].nDeviceID = devices[i].id;
        pSoundDevices[i].nMaxInputChannels = devices[i].max_input_channels;
        pSoundDevices[i].nMaxOutputChannels = devices[i].max_output_channels;
        pSoundDevices[i].nDefaultSampleRate = devices[i].default_samplerate;
        pSoundDevices[i].bSupports3D = (devices[i].features & SOUNDDEVICEFEATURE_3DPOSITION);
        pSoundDevices[i].nSoundSystem = static_cast<SoundSystem>(devices[i].soundsystem);
        pSoundDevices[i].uSoundDeviceFeatures = devices[i].features;

        tstrsncpy(pSoundDevices[i].szDeviceID, 
                        devices[i].deviceid.c_str(), 
                        TT_STRLEN);
        pSoundDevices[i].nWaveDeviceID = devices[i].wavedeviceid;

        auto is = devices[i].input_samplerates.begin();
        for(int & inputSampleRate : pSoundDevices[i].inputSampleRates)
        {
            if(is != devices[i].input_samplerates.end())
            {
                inputSampleRate = *is;
                is++;
            }
            else
            {
                inputSampleRate = 0;
            }
        }

        is = devices[i].output_samplerates.begin();
        for(int & outputSampleRate : pSoundDevices[i].outputSampleRates)
        {
            if(is != devices[i].output_samplerates.end())
            {
                outputSampleRate = *is;
                is++;
            }
            else
            {
                outputSampleRate = 0;
            }
        }

    }
    *lpnHowMany = static_cast<INT32>(lessDevs);
    return TRUE;
}

TEAMTALKDLL_API TTBOOL TT_RestartSoundSystem(void)
{
    return static_cast<TTBOOL>(soundsystem::GetInstance()->RestartSoundSystem());
}

TEAMTALKDLL_API TTSoundLoop* TT_StartSoundLoopbackTest(IN INT32 nInputDeviceID, 
                                                       IN INT32 nOutputDeviceID,
                                                       IN INT32 nSampleRate,
                                                       IN INT32 nChannels,
                                                       IN TTBOOL bDuplexMode,
                                                       IN const SpeexDSP* lpSpeexDSP)
{
    AudioPreprocessor preprocessor = {};
    preprocessor.nPreprocessor = NO_AUDIOPREPROCESSOR;
    if (lpSpeexDSP != nullptr)
    {
        preprocessor.nPreprocessor = SPEEXDSP_AUDIOPREPROCESSOR;
        preprocessor.speexdsp = *lpSpeexDSP;
    }
    
    SoundDeviceEffects const effects = {};
    return TT_StartSoundLoopbackTestEx(nInputDeviceID, nOutputDeviceID, nSampleRate,
                                       nChannels, bDuplexMode, &preprocessor, &effects);
}

TEAMTALKDLL_API TTSoundLoop* TT_StartSoundLoopbackTestEx(IN INT32 nInputDeviceID,
                                                         IN INT32 nOutputDeviceID,
                                                         IN INT32 nSampleRate,
                                                         IN INT32 nChannels,
                                                         IN TTBOOL bDuplexMode,
                                                         IN const AudioPreprocessor* lpAudioPreprocessor,
                                                         IN const SoundDeviceEffects* lpSoundDeviceEffects)
{
    bool agc_enable = false;
    bool denoise_enable = false;
    bool aec_enable = false;
    int noisesuppressdb = 0;
    soundsystem::SoundDeviceFeatures sndfeatures = soundsystem::SOUNDDEVICEFEATURE_NONE;

#if defined(ENABLE_SPEEXDSP)
    SpeexAGC agc;
    SpeexAEC aec;
#endif

#if defined(ENABLE_WEBRTC)
    webrtc::AudioProcessing::Config apm_cfg;
#endif
    
    int gainlevel = GAIN_NORMAL;
    StereoMask stereo = ToStereoMask(false, false);

    if (lpAudioPreprocessor != nullptr)
    {
        switch (lpAudioPreprocessor->nPreprocessor)
        {
        case SPEEXDSP_AUDIOPREPROCESSOR :
#if defined(ENABLE_SPEEXDSP)
            agc_enable = (lpAudioPreprocessor->speexdsp.bEnableAGC != 0);
            agc.gain_level = static_cast<float>(lpAudioPreprocessor->speexdsp.nGainLevel);
            agc.max_increment = lpAudioPreprocessor->speexdsp.nMaxIncDBSec;
            agc.max_decrement = lpAudioPreprocessor->speexdsp.nMaxDecDBSec;
            agc.max_gain = lpAudioPreprocessor->speexdsp.nMaxGainDB;
        
            denoise_enable = (lpAudioPreprocessor->speexdsp.bEnableDenoise != 0);
            noisesuppressdb = lpAudioPreprocessor->speexdsp.nMaxNoiseSuppressDB;
        
            aec_enable = (lpAudioPreprocessor->speexdsp.bEnableEchoCancellation != 0);
            aec.suppress_level = lpAudioPreprocessor->speexdsp.nEchoSuppress;
            aec.suppress_active = lpAudioPreprocessor->speexdsp.nEchoSuppressActive;
#else
            return FALSE;
#endif
            break;
        case TEAMTALK_AUDIOPREPROCESSOR :
            gainlevel = lpAudioPreprocessor->ttpreprocessor.nGainLevel;
            
            stereo = ToStereoMask(lpAudioPreprocessor->ttpreprocessor.bMuteLeftSpeaker != 0,
                                  lpAudioPreprocessor->ttpreprocessor.bMuteRightSpeaker != 0);
            break;
        case WEBRTC_AUDIOPREPROCESSOR :
#if defined(ENABLE_WEBRTC)
            Convert(lpAudioPreprocessor->webrtc, apm_cfg);
#else
            return FALSE;
#endif
            break;
        case NO_AUDIOPREPROCESSOR :
        case WEBRTC_AUDIOPREPROCESSOR_OBSOLETE_R4332 :
            break;
        }
    }

    if (lpSoundDeviceEffects != nullptr)
    {
        teamtalk::SoundDeviceEffects effects;
        Convert(*lpSoundDeviceEffects, effects);
        sndfeatures = teamtalk::GetSoundDeviceFeatures(effects);
    }

    std::shared_ptr<SoundLoopback> const pSoundLoopBack = std::make_shared<SoundLoopback>();

    TTBOOL b = 0;
    if (bDuplexMode != 0)
    {
        b = static_cast<TTBOOL>(pSoundLoopBack->StartDuplexTest(nInputDeviceID, 
                                            nOutputDeviceID, 
                                            nSampleRate, nChannels
#if defined(ENABLE_SPEEXDSP)
                                            , agc_enable, agc,
                                            denoise_enable, 
                                            noisesuppressdb,
                                            aec_enable, 
                                            aec
#endif
#if defined(ENABLE_WEBRTC)
                                            , apm_cfg
#endif
                                            , gainlevel, stereo,
                                            sndfeatures));
    }
    else
    {
        b = static_cast<TTBOOL>(pSoundLoopBack->StartTest(nInputDeviceID, 
                                       nOutputDeviceID, 
                                       nSampleRate, nChannels
#if defined(ENABLE_SPEEXDSP)
                                       , agc_enable, agc,
                                       denoise_enable, 
                                       noisesuppressdb,
                                       aec_enable, 
                                       aec
#endif
#if defined(ENABLE_WEBRTC)
                                      , apm_cfg
#endif
                                      , gainlevel, stereo,
                                      sndfeatures));
    }

    if (b == 0)
    {
        return nullptr;
    }
    else
    {
        std::scoped_lock const g(soundloops_mutex);
        soundloops.insert(pSoundLoopBack);
    }
    return pSoundLoopBack.get();
}


TEAMTALKDLL_API TTBOOL TT_CloseSoundLoopbackTest(IN TTSoundLoop* lpTTSoundLoop)
{
    std::scoped_lock const g(soundloops_mutex);
    auto i = std::ranges::find_if(soundloops,
                          [lpTTSoundLoop](const std::shared_ptr<SoundLoopback>& ptr)
                          {
                              return ptr.get() == lpTTSoundLoop;
                          });
    if (i != soundloops.end())
    {
        auto const b = static_cast<TTBOOL>((*i)->StopTest());
        soundloops.erase(i);
        return b;
    }

    return FALSE;
}

TEAMTALKDLL_API TTBOOL TT_InitSoundDuplexDevices(IN TTInstance* lpTTInstance, 
                                                 IN INT32 nInputDeviceID,
                                                 IN INT32 nOutputDeviceID)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    return static_cast<TTBOOL>(clientnode->InitSoundDuplexDevices(nInputDeviceID, nOutputDeviceID));
}

TEAMTALKDLL_API TTBOOL TT_InitSoundInputDevice(IN TTInstance* lpTTInstance, 
                                               IN INT32 nInputDeviceID)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    return static_cast<TTBOOL>(clientnode->InitSoundInputDevice(nInputDeviceID));
}

TEAMTALKDLL_API TTBOOL TT_InitSoundInputSharedDevice(IN INT32 nSampleRate,
                                                     IN INT32 nChannels,
                                                     IN INT32 nFrameSize)
{
    return static_cast<TTBOOL>(soundsystem::GetInstance()->InitSharedInputDevice(nSampleRate,
                                                             nChannels,
                                                             nFrameSize));
}

TEAMTALKDLL_API TTBOOL TT_InitSoundOutputDevice(IN TTInstance* lpTTInstance, 
                                                IN INT32 nOutputDeviceID)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    return static_cast<TTBOOL>(clientnode->InitSoundOutputDevice(nOutputDeviceID));
}

TEAMTALKDLL_API TTBOOL TT_InitSoundOutputSharedDevice(IN INT32 nSampleRate,
                                                      IN INT32 nChannels,
                                                      IN INT32 nFrameSize)
{
    return static_cast<TTBOOL>(soundsystem::GetInstance()->InitSharedOutputDevice(nSampleRate,
                                                              nChannels,
                                                              nFrameSize));
}

TEAMTALKDLL_API TTBOOL TT_CloseSoundInputDevice(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    return static_cast<TTBOOL>(clientnode->CloseSoundInputDevice());
}

TEAMTALKDLL_API TTBOOL TT_CloseSoundOutputDevice(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    return static_cast<TTBOOL>(clientnode->CloseSoundOutputDevice());
}

TEAMTALKDLL_API TTBOOL TT_CloseSoundDuplexDevices(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    return static_cast<TTBOOL>(clientnode->CloseSoundDuplexDevices());
}

TEAMTALKDLL_API TTBOOL TT_SetSoundDeviceEffects(IN TTInstance* lpTTInstance,
                                                IN const SoundDeviceEffects* lpSoundDeviceEffects)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    teamtalk::SoundDeviceEffects prop;
    Convert(*lpSoundDeviceEffects, prop);
    
    return static_cast<TTBOOL>(clientnode->SetSoundDeviceEffects(prop));
}

TEAMTALKDLL_API TTBOOL TT_GetSoundDeviceEffects(IN TTInstance* lpTTInstance,
                                                OUT SoundDeviceEffects* lpSoundDeviceEffect)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    Convert(clientnode->GetSoundDeviceEffects(), *lpSoundDeviceEffect);
    return TRUE;
}


TEAMTALKDLL_API INT32 TT_GetSoundInputLevel(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, SOUND_VU_MIN);
    return clientnode->GetCurrentVoiceLevel();
}

TEAMTALKDLL_API TTBOOL TT_SetSoundInputGainLevel(IN TTInstance* lpTTInstance, IN INT32 nLevel)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    return static_cast<TTBOOL>(clientnode->SetVoiceGainLevel(nLevel));
}

TEAMTALKDLL_API INT32 TT_GetSoundInputGainLevel(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, SOUND_GAIN_MIN);
    return clientnode->GetVoiceGainLevel();
}

TEAMTALKDLL_API TTBOOL TT_SetSoundInputPreprocess(IN TTInstance* lpTTInstance,
                                                  const IN SpeexDSP* lpSpeexDSP)
{
    AudioPreprocessor preprocess;
    preprocess.nPreprocessor = SPEEXDSP_AUDIOPREPROCESSOR;
    preprocess.speexdsp = *lpSpeexDSP;
    return TT_SetSoundInputPreprocessEx(lpTTInstance, &preprocess);
}

TEAMTALKDLL_API TTBOOL TT_GetSoundInputPreprocess(IN TTInstance* lpTTInstance,
                                                  OUT SpeexDSP* lpSpeexDSP)
{
    AudioPreprocessor preprocess = {};
    if (TT_GetSoundInputPreprocessEx(lpTTInstance, &preprocess) == 0)
        return FALSE;
    
    if (preprocess.nPreprocessor == SPEEXDSP_AUDIOPREPROCESSOR)
    {
        *lpSpeexDSP = preprocess.speexdsp;
        return TRUE;
    }
    return FALSE;
}

TEAMTALKDLL_API TTBOOL TT_SetSoundInputPreprocessEx(IN TTInstance* lpTTInstance,
                                                    IN const AudioPreprocessor* lpAudioPreprocessor)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    teamtalk::AudioPreprocessor preprocess;
    Convert(*lpAudioPreprocessor, preprocess);
    return static_cast<TTBOOL>(clientnode->SetSoundPreprocess(preprocess));
}
    
TEAMTALKDLL_API TTBOOL TT_GetSoundInputPreprocessEx(IN TTInstance* lpTTInstance,
                                                    OUT AudioPreprocessor* lpAudioPreprocessor)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    Convert(clientnode->GetSoundProperties().preprocessor, *lpAudioPreprocessor);
    return TRUE;
}

TEAMTALKDLL_API TTBOOL TT_SetSoundOutputVolume(IN TTInstance* lpTTInstance, IN INT32 nVolume)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    return static_cast<TTBOOL>(clientnode->SetSoundOutputVolume(nVolume));
}

TEAMTALKDLL_API INT32 TT_GetSoundOutputVolume(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, SOUND_VOLUME_MIN);
    return clientnode->GetSoundOutputVolume();
}

TEAMTALKDLL_API TTBOOL TT_SetSoundOutputMute(IN TTInstance* lpTTInstance, IN TTBOOL bMuteAll)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    return static_cast<TTBOOL>(clientnode->MuteAll(bMuteAll != 0));
}

TEAMTALKDLL_API TTBOOL TT_EnableVoiceTransmission(IN TTInstance* lpTTInstance,
                                                  IN TTBOOL bEnable)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    return static_cast<TTBOOL>(clientnode->EnableVoiceTransmission(bEnable != 0));
}

TEAMTALKDLL_API TTBOOL TT_EnableVoiceActivation(IN TTInstance* lpTTInstance,
                                                IN TTBOOL bEnable)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    return static_cast<TTBOOL>(clientnode->EnableVoiceActivation(bEnable != 0));
}

TEAMTALKDLL_API TTBOOL TT_SetVoiceActivationLevel(IN TTInstance* lpTTInstance, 
                                                  IN INT32 nLevel)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    if(nLevel >= SOUND_VU_MIN || nLevel <= SOUND_VU_MAX)
    {
        clientnode->SetVoiceActivationLevel(nLevel);
        return TRUE;
    }
    return FALSE;
}

TEAMTALKDLL_API INT32 TT_GetVoiceActivationLevel(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, SOUND_VU_MIN);

    return clientnode->GetVoiceActivationLevel();
}

TEAMTALKDLL_API TTBOOL TT_SetVoiceActivationStopDelay(IN TTInstance* lpTTInstance,
                                                      IN INT32 nDelayMSec)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    clientnode->SetVoiceActivationStoppedDelay(nDelayMSec);
    return TRUE;
}

TEAMTALKDLL_API INT32 TT_GetVoiceActivationStopDelay(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);
    return clientnode->GetVoiceActivationStoppedDelay();
}

TEAMTALKDLL_API TTBOOL TT_Enable3DSoundPositioning(IN TTInstance* lpTTInstance, 
                                                   IN TTBOOL bEnable)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    return static_cast<TTBOOL>(clientnode->EnableAutoPositioning(bEnable != 0));
}

TEAMTALKDLL_API TTBOOL TT_AutoPositionUsers(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    return static_cast<TTBOOL>(clientnode->AutoPositionUsers());
}

TEAMTALKDLL_API TTBOOL TT_EnableAudioBlockEvent(IN TTInstance* lpTTInstance,
                                                IN INT32 nUserID,
                                                IN StreamTypes uStreamTypes,
                                                IN TTBOOL bEnable)
{
    return TT_EnableAudioBlockEventEx(lpTTInstance, nUserID, uStreamTypes, nullptr, bEnable);
}

TEAMTALKDLL_API TTBOOL TT_EnableAudioBlockEventEx(IN TTInstance* lpTTInstance,
                                                  IN INT32 nUserID,
                                                  IN StreamTypes uStreamTypes,
                                                  IN const AudioFormat* lpAudioFormat,
                                                  IN TTBOOL bEnable)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    media::AudioFormat const fmt = ((lpAudioFormat != nullptr) ? media::AudioFormat(lpAudioFormat->nSampleRate,
                                                                 lpAudioFormat->nChannels)
                              : media::AudioFormat());
    
    
    
    return static_cast<TTBOOL>(clientnode->EnableAudioBlockCallback(nUserID, static_cast<teamtalk::StreamTypes>(uStreamTypes),
                                                                    fmt, bEnable != 0));
}

TEAMTALKDLL_API TTBOOL TT_InsertAudioBlock(IN TTInstance* lpTTInstance,
                                           IN const AudioBlock* lpAudioBlock)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    if (lpAudioBlock != nullptr)
    {
        media::AudioFrame const frm(media::AudioFormat(lpAudioBlock->nSampleRate, lpAudioBlock->nChannels),
                              reinterpret_cast<short*>(lpAudioBlock->lpRawAudio), lpAudioBlock->nSamples);
        return static_cast<TTBOOL>(clientnode->QueueAudioInput(frm, lpAudioBlock->nStreamID));
    }
    
            // end session
    return static_cast<TTBOOL>(clientnode->QueueAudioInput(media::AudioFrame(), 0));
   
}

TEAMTALKDLL_API TTBOOL TT_StartRecordingMuxedAudioFile(IN TTInstance* lpTTInstance,
                                                       IN const AudioCodec* lpAudioCodec,
                                                       IN const TTCHAR* szAudioFileName,
                                                       IN AudioFileFormat uAFF)
{
    return TT_StartRecordingMuxedStreams(lpTTInstance, STREAMTYPE_VOICE, lpAudioCodec, szAudioFileName, uAFF);
}

TEAMTALKDLL_API TTBOOL TT_StartRecordingMuxedStreams(IN TTInstance* lpTTInstance,
                                                     IN StreamTypes uStreamTypes,
                                                     IN const AudioCodec* lpAudioCodec,
                                                     IN const TTCHAR* szAudioFileName,
                                                     IN AudioFileFormat uAFF)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    teamtalk::AudioCodec codec;
    if((lpAudioCodec == nullptr) || !Convert(*lpAudioCodec, codec))
        return FALSE;

    return static_cast<TTBOOL>(clientnode->StartRecordingMuxedAudioFile(codec, uStreamTypes, szAudioFileName,
                                                    teamtalk::AudioFileFormat(uAFF)));
}

TEAMTALKDLL_API TTBOOL TT_StartRecordingMuxedAudioFileEx(IN TTInstance* lpTTInstance,
                                                         IN INT32 nChannelID,
                                                         IN const TTCHAR* szAudioFileName,
                                                         IN AudioFileFormat uAFF)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    
    return static_cast<TTBOOL>(clientnode->StartRecordingMuxedAudioFile(nChannelID, STREAMTYPE_VOICE, szAudioFileName,
                                                    teamtalk::AudioFileFormat(uAFF)));
}

TEAMTALKDLL_API TTBOOL TT_StopRecordingMuxedAudioFile(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    
    clientnode->StopRecordingMuxedAudioFile();
    return TRUE;
}

TEAMTALKDLL_API TTBOOL TT_StopRecordingMuxedAudioFileEx(IN TTInstance* lpTTInstance,
                                                        IN INT32 nChannelID)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    
    clientnode->StopRecordingMuxedAudioFile(nChannelID);
    return TRUE;
}

TEAMTALKDLL_API TTBOOL TT_StartVideoCaptureTransmission(IN TTInstance* lpTTInstance,
                                                        IN const VideoCodec* lpVideoCodec)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    teamtalk::VideoCodec codec;
    Convert(*lpVideoCodec, codec);
    if(lpVideoCodec != nullptr)
        Convert(*lpVideoCodec, codec);
    else
        codec.codec = teamtalk::CODEC_NO_CODEC;

    return static_cast<TTBOOL>(clientnode->OpenVideoCaptureSession(codec));
}

TEAMTALKDLL_API TTBOOL TT_StopVideoCaptureTransmission(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    clientnode->CloseVideoCaptureSession();
    return TRUE;
}

TEAMTALKDLL_API TTBOOL TT_GetVideoCaptureDevices(IN OUT VideoCaptureDevice* lpVideoDevices,
                                                 IN OUT INT32* lpnHowMany)
{
    if(lpnHowMany == nullptr)
        return FALSE;

    auto videocapture = VideoCapture::Create();

    vidcap_devices_t devs = videocapture->GetDevices();
    if(lpVideoDevices == nullptr)
    {
        *lpnHowMany = static_cast<INT32>(devs.size());
        return TRUE;
    }
    size_t const lessDevs = static_cast<size_t>(*lpnHowMany) < devs.size()?*lpnHowMany:devs.size();
    for(size_t i=0;i<lessDevs;i++)
    {
        tstrsncpy(lpVideoDevices[i].szCaptureAPI, 
                         devs[i].api.c_str(),
                         TT_STRLEN);
        tstrsncpy(lpVideoDevices[i].szDeviceName, 
                         devs[i].devicename.c_str(), 
                         TT_STRLEN);
        tstrsncpy(lpVideoDevices[i].szDeviceID, 
                         devs[i].deviceid.c_str(), 
                         TT_STRLEN);

        memset(lpVideoDevices[i].videoFormats, 0, sizeof(lpVideoDevices->videoFormats));
        size_t lessFormats = sizeof(lpVideoDevices->videoFormats)/sizeof(lpVideoDevices->videoFormats[0]);
        TTASSERT(lessFormats == TT_VIDEOFORMATS_MAX);
        lessFormats = lessFormats<devs[i].vidcapformats.size()?lessFormats:devs[i].vidcapformats.size();
        lpVideoDevices[i].nVideoFormatsCount = static_cast<INT32>(lessFormats);
        for(size_t j=0;j<lessFormats;j++)
        {
            lpVideoDevices[i].videoFormats[j].nWidth = devs[i].vidcapformats[j].width;
            lpVideoDevices[i].videoFormats[j].nHeight = devs[i].vidcapformats[j].height;
            lpVideoDevices[i].videoFormats[j].nFPS_Numerator = devs[i].vidcapformats[j].fps_numerator;
            lpVideoDevices[i].videoFormats[j].nFPS_Denominator = devs[i].vidcapformats[j].fps_denominator;
            lpVideoDevices[i].videoFormats[j].picFourCC = static_cast<FourCC>(devs[i].vidcapformats[j].fourcc);
        }
    }
    *lpnHowMany = static_cast<INT32>(lessDevs);
    return TRUE;
}

TEAMTALKDLL_API TTBOOL TT_InitVideoCaptureDevice(IN TTInstance* lpTTInstance,
                                                 IN const TTCHAR* szDeviceID,
                                                 IN const VideoFormat* lpVideoFormat)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    if(lpVideoFormat == nullptr)
        return FALSE;

    media::VideoFormat cap_format;
    Convert(*lpVideoFormat, cap_format);

    return static_cast<TTBOOL>(clientnode->InitVideoCapture(szDeviceID, cap_format));
}

TEAMTALKDLL_API TTBOOL TT_CloseVideoCaptureDevice(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    clientnode->CloseVideoCapture();
    return TRUE;
}

#ifdef WIN32
TEAMTALKDLL_API TTBOOL TT_PaintVideoFrame(IN HDC hDC,
                                          IN INT32 XDest,
                                          IN INT32 YDest,
                                          IN INT32 nDestWidth,
                                          IN INT32 nDestHeight,
                                          IN VideoFrame* lpVideoFrame)
{
    if(lpVideoFrame == nullptr)
        return FALSE;

    TTASSERT(RGB32_BYTES(lpVideoFrame->nWidth, lpVideoFrame->nHeight) == lpVideoFrame->nFrameBufferSize);

    if(RGB32_BYTES(lpVideoFrame->nWidth, lpVideoFrame->nHeight) != lpVideoFrame->nFrameBufferSize)
        return FALSE;

    BITMAPINFOHEADER bmh = {};
    BITMAPINFO bmi = {};
    bmh.biSize = sizeof(bmh);
    bmh.biWidth = lpVideoFrame->nWidth;
    bmh.biHeight = lpVideoFrame->nHeight*-1; //flip image (top down)
    bmh.biPlanes = 1;
    bmh.biBitCount = 32;
    bmh.biCompression = BI_RGB;
    bmh.biSizeImage = 0;
    bmh.biXPelsPerMeter = 0;
    bmh.biYPelsPerMeter = 0;
    bmh.biClrUsed = 0;
    bmh.biClrImportant = 0;
    bmi.bmiHeader = bmh;
    BOOL b = StretchDIBits(hDC, XDest, YDest, nDestWidth, nDestHeight, 0, 0, 
                           bmh.biWidth, bmh.biHeight*-1, lpVideoFrame->frameBuffer, 
                           &bmi, DIB_RGB_COLORS, SRCCOPY);
    TTASSERT(b);
    return b;
}

TEAMTALKDLL_API TTBOOL TT_PaintVideoFrameEx(IN HDC hDC,
                                            IN INT32 XDest,
                                            IN INT32 YDest,
                                            IN INT32 nDestWidth,
                                            IN INT32 nDestHeight,
                                            IN INT32 XSrc,
                                            IN INT32 YSrc,
                                            IN INT32 nSrcWidth,
                                            IN INT32 nSrcHeight,
                                            IN VideoFrame* lpVideoFrame)
{
    if((lpVideoFrame == nullptr) ||
       XSrc + nSrcWidth > lpVideoFrame->nWidth || 
       YSrc + nSrcHeight > lpVideoFrame->nHeight)
        return FALSE;

    TTASSERT(RGB32_BYTES(lpVideoFrame->nWidth, lpVideoFrame->nHeight) == lpVideoFrame->nFrameBufferSize);
    if(RGB32_BYTES(lpVideoFrame->nWidth, lpVideoFrame->nHeight) != lpVideoFrame->nFrameBufferSize)
        return FALSE;

    BITMAPINFOHEADER bmh = {};
    BITMAPINFO bmi = {};
    bmh.biSize = sizeof(bmh);
    bmh.biWidth = lpVideoFrame->nWidth;
    bmh.biHeight = lpVideoFrame->nHeight*-1; //flip image
    bmh.biPlanes = 1;
    bmh.biBitCount = 32;
    bmh.biCompression = BI_RGB;
    bmh.biSizeImage = 0;
    bmh.biXPelsPerMeter = 0;
    bmh.biYPelsPerMeter = 0;
    bmh.biClrUsed = 0;
    bmh.biClrImportant = 0;
    bmi.bmiHeader = bmh;
    BOOL b = StretchDIBits(hDC, XDest, YDest, nDestWidth, nDestHeight, XSrc,
                           YSrc, nSrcWidth, nSrcHeight, lpVideoFrame->frameBuffer, 
                           &bmi, DIB_RGB_COLORS, SRCCOPY);
    TTASSERT(b);
    return b;
}
#endif

TEAMTALKDLL_API VideoFrame* TT_AcquireUserVideoCaptureFrame(IN TTInstance* lpTTInstance,
                                                            IN INT32 nUserID)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    auto inst = GetClient(lpTTInstance);
    if (!inst)
        return nullptr;

    std::unique_ptr<MsgBlock> mb;

    if(nUserID == 0)
    {
        mb = clientnode->AcquireVideoCaptureFrame();
        if(mb == nullptr)
            return nullptr;
    }
    else
    {
        //try and extract new one
        clientuser_t const user = clientnode->GetUser(nUserID);
        if(!user)
            return nullptr;
        mb = user->GetVideoCaptureFrame(g);
    }

    if(mb != nullptr)
    {
        auto* frm = VideoFrameFromMsgBlock(*mb);
        VideoFrame* lpVideoFrame = inst->PushVideoFrame(std::move(mb));
        if(lpVideoFrame != nullptr)
        {
            Convert(*frm, *lpVideoFrame);
            return lpVideoFrame;
        }
        //else 'mb' is deleted by PushVideoFrame()
    }
    return nullptr;
}

TEAMTALKDLL_API TTBOOL TT_ReleaseUserVideoCaptureFrame(IN TTInstance* lpTTInstance,
                                                       IN VideoFrame* lpVideoFrame)
{
    if(lpVideoFrame == nullptr)
        return FALSE;

    clientnode_t clientnode; 
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    auto inst = GetClient(lpTTInstance);
    if (!inst)
        return FALSE;
    return static_cast<TTBOOL>(inst->RemoveVideoFrame(lpVideoFrame));
}

TEAMTALKDLL_API ClientFlags TT_GetFlags(IN TTInstance* lpTTInstance)
{    
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, ::CLIENT_CLOSED);
    return static_cast<ClientFlags>(clientnode->GetFlags());
}

TEAMTALKDLL_API TTBOOL TT_SetLicenseInformation(IN const TTCHAR szRegName[TT_STRLEN],
                                                IN const TTCHAR szRegKey[TT_STRLEN])
{
    if((szRegName == nullptr) || (szRegKey == nullptr))
        return FALSE;

    if (ACE_OS::strlen(szRegName) < REG_NAME_MIN)
        return FALSE;

    g_lpszRegName = szRegName;
    g_lpszRegKey = szRegKey;

    return TRUE;
}

TEAMTALKDLL_API TTBOOL TT_SetEncryptionContext(IN TTInstance* lpTTInstance,
                                               const EncryptionContext* lpEncryptionContext)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    ACE_SSL_Context* context = clientnode->SetupEncryptionContext();
    if (context == nullptr)
        return FALSE;

    return static_cast<TTBOOL>(SetupEncryptionContext(*lpEncryptionContext, context));
}

TEAMTALKDLL_API TTBOOL TT_Connect(IN TTInstance* lpTTInstance,
                                  IN const TTCHAR* szHostAddress, 
                                  IN INT32 nTcpPort, 
                                  IN INT32 nUdpPort, 
                                  IN INT32 nLocalTcpPort, 
                                  IN INT32 nLocalUdpPort,
                                  IN TTBOOL bEncrypted)
{
    return TT_ConnectSysID(lpTTInstance, szHostAddress, nTcpPort, nUdpPort, 
                           nLocalTcpPort, nLocalUdpPort, bEncrypted, SERVER_WELCOME);
}

TEAMTALKDLL_API TTBOOL TT_ConnectSysID(IN TTInstance* lpTTInstance,
                                       IN const TTCHAR* szHostAddress, 
                                       IN INT32 nTcpPort, 
                                       IN INT32 nUdpPort, 
                                       IN INT32 nLocalTcpPort, 
                                       IN INT32 nLocalUdpPort,
                                       IN TTBOOL bEncrypted,
                                       IN const TTCHAR* szSystemID)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    if(szHostAddress == nullptr)
        return FALSE;

    return static_cast<TTBOOL>(clientnode->Connect(bEncrypted != 0, szHostAddress, nTcpPort, nUdpPort, 
                                szSystemID, TTEXT(""), nLocalTcpPort, 
                                nLocalUdpPort));
}

TEAMTALKDLL_API TTBOOL TT_ConnectEx(IN TTInstance* lpTTInstance,
                                    IN const TTCHAR* szHostAddress,
                                    IN INT32 nTcpPort,
                                    IN INT32 nUdpPort,
                                    IN const TTCHAR* szBindIPAddr,
                                    IN INT32 nLocalTcpPort,
                                    IN INT32 nLocalUdpPort,
                                    IN TTBOOL bEncrypted)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    if((szHostAddress == nullptr) || (szBindIPAddr == nullptr))
        return FALSE;

    return static_cast<TTBOOL>(clientnode->Connect(bEncrypted != 0, szHostAddress, nTcpPort, nUdpPort, 
                                SERVER_WELCOME, szBindIPAddr, nLocalTcpPort, 
                                nLocalUdpPort));
}

TEAMTALKDLL_API TTBOOL TT_Disconnect(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    clientnode->Disconnect();
    return TRUE;
}

TEAMTALKDLL_API TTBOOL TT_QueryMaxPayload(IN TTInstance* lpTTInstance,
                                          IN INT32  /*nUserID*/)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    return static_cast<TTBOOL>(clientnode->StartMTUQuery());
}

TEAMTALKDLL_API TTBOOL TT_GetClientStatistics(IN TTInstance* lpTTInstance,
                                              OUT ClientStatistics* lpClientStatistics)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    if(lpClientStatistics == nullptr)
        return FALSE;

    teamtalk::ClientStats stats;
    if(clientnode->GetClientStatistics(stats))
    {
        Convert(stats, *lpClientStatistics);
        return TRUE;
    }
    return FALSE;
}

TEAMTALKDLL_API TTBOOL TT_SetClientKeepAlive(IN TTInstance* lpTTInstance,
                                             IN const ClientKeepAlive* lpClientKeepAlive)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    teamtalk::ClientKeepAlive ka;
    Convert(*lpClientKeepAlive, ka);
    clientnode->UpdateKeepAlive(ka);
    return TRUE;
}

TEAMTALKDLL_API TTBOOL TT_GetClientKeepAlive(IN TTInstance* lpTTInstance,
                                             OUT ClientKeepAlive* lpClientKeepAlive)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    teamtalk::ClientKeepAlive const ka = clientnode->GetKeepAlive();
    Convert(ka, *lpClientKeepAlive);
    return TRUE;
}

TEAMTALKDLL_API INT32 TT_DoPing(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);

    return clientnode->DoPing(true);
}

TEAMTALKDLL_API INT32 TT_DoLogin(IN TTInstance* lpTTInstance,
                                 IN const TTCHAR* szNickname, 
                                 IN const TTCHAR* szUsername,
                                 IN const TTCHAR* szPassword)
{
    return TT_DoLoginEx(lpTTInstance, szNickname, szUsername, 
                        szPassword, TTEXT(""));
}

TEAMTALKDLL_API INT32 TT_DoLoginEx(IN TTInstance* lpTTInstance,
                                   IN const TTCHAR* szNickname, 
                                   IN const TTCHAR* szUsername,
                                   IN const TTCHAR* szPassword,
                                   IN const TTCHAR* szClientName)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);

    if((szNickname != nullptr) && (szUsername != nullptr) && (szPassword != nullptr) && (szClientName != nullptr))
        return clientnode->DoLogin(szNickname, szUsername, 
                                    szPassword, szClientName);
    return -1;
}

TEAMTALKDLL_API INT32 TT_DoLogout(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);

    return clientnode->DoLogout();
}

TEAMTALKDLL_API INT32 TT_DoJoinChannel(IN TTInstance* lpTTInstance,
                                       IN const Channel* lpChannel)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);

    teamtalk::ChannelProp prop;
    if((lpChannel == nullptr) || !Convert(*lpChannel, prop))
        return -1;

    return clientnode->DoJoinChannel(prop, false);
}

TEAMTALKDLL_API INT32 TT_DoJoinChannelByID(IN TTInstance* lpTTInstance,
                                           IN INT32 nChannelID, 
                                           IN const TTCHAR* szPassword)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);
    if(szPassword != nullptr)
    {
        teamtalk::ChannelProp prop;
        prop.channelid = nChannelID;
        prop.passwd = szPassword;
        return clientnode->DoJoinChannel(prop, true);
    }
    return -1;
}


TEAMTALKDLL_API INT32 TT_DoLeaveChannel(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);

    return clientnode->DoLeaveChannel();
}

TEAMTALKDLL_API INT32 TT_DoChangeNickname(IN TTInstance* lpTTInstance,
                                          IN const TTCHAR* szNewNick)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);
    if( szNewNick != nullptr )
        return clientnode->DoChangeNickname(szNewNick);
    return -1;
}

TEAMTALKDLL_API INT32 TT_DoChangeStatus(IN TTInstance* lpTTInstance,
                                        IN INT32 nStatusMode, 
                                        IN const TTCHAR* szStatusMessage)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);

    if(szStatusMessage != nullptr)
        return clientnode->DoChangeStatus(nStatusMode, szStatusMessage);
    return -1;
}

TEAMTALKDLL_API INT32 TT_DoTextMessage(IN TTInstance* lpTTInstance,
                                       IN const TextMessage* lpTextMessage)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);

    if(lpTextMessage != nullptr)
    {
        teamtalk::TextMessage msg;
        Convert(*lpTextMessage, msg);
        return clientnode->DoTextMessage(msg);
    }
    return -1;
}

TEAMTALKDLL_API INT32 TT_DoChannelOp(IN TTInstance* lpTTInstance,
                                     IN INT32 nUserID,
                                     IN INT32 nChannelID,
                                     IN TTBOOL bMakeOperator)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);
    return clientnode->DoChannelOperator(nUserID, nChannelID, tstring(), 
                                          bMakeOperator != 0);
}

TEAMTALKDLL_API INT32 TT_DoChannelOpEx(IN TTInstance* lpTTInstance,
                                       IN INT32 nUserID,
                                       IN INT32 nChannelID,
                                       IN const TTCHAR* szOpPassword,
                                       IN TTBOOL bMakeOperator)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);
    if(szOpPassword == nullptr)
        return -1;
    return clientnode->DoChannelOperator(nUserID, nChannelID, 
                                          szOpPassword,
                                          bMakeOperator != 0);
}

TEAMTALKDLL_API INT32 TT_DoKickUser(IN TTInstance* lpTTInstance,
                                    IN INT32 nUserID,
                                    IN INT32 nChannelID)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);

    return clientnode->DoKickUser(nUserID, nChannelID);
}

TEAMTALKDLL_API INT32 TT_DoSendFile(IN TTInstance* lpTTInstance,
                                    IN INT32 nChannelID,
                                    IN const TTCHAR* szLocalFilePath)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);

    std::error_code ec;
    if (szLocalFilePath != nullptr && std::filesystem::exists(szLocalFilePath, ec))
        return clientnode->DoFileSend(nChannelID, szLocalFilePath);
    return -1;
}

TEAMTALKDLL_API INT32 TT_DoRecvFile(IN TTInstance* lpTTInstance,
                                    IN INT32 nChannelID,
                                    IN INT32 nFileID, 
                                    IN const TTCHAR* szLocalFilePath)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);

    if(szLocalFilePath != nullptr)
    {
        clientchannel_t const chan = clientnode->GetChannel(nChannelID);
        teamtalk::RemoteFile remotefile;
        if(chan && chan->GetFile(nFileID, remotefile))
            return clientnode->DoFileRecv(nChannelID, szLocalFilePath,
                                           remotefile.filename);
    }
    return -1;

}

TEAMTALKDLL_API INT32 TT_DoDeleteFile(IN TTInstance* lpTTInstance, 
                                      IN INT32 nChannelID,
                                      IN INT32 nFileID)                                          

{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);

    clientchannel_t const chan = clientnode->GetChannel(nChannelID);
    teamtalk::RemoteFile remotefile;
    if(chan && chan->GetFile(nFileID, remotefile))
        return clientnode->DoFileDelete(nChannelID, remotefile.filename);
    return -1;
}

TEAMTALKDLL_API TTBOOL TT_GetServerProperties(IN TTInstance* lpTTInstance,
                                              OUT ServerProperties* lpServerProperties)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    teamtalk::ServerInfo prop;
    if(clientnode->GetServerInfo(prop) && (lpServerProperties != nullptr))
    {
        Convert(prop, *lpServerProperties);
        return TRUE;
    }
    return FALSE;
}

TEAMTALKDLL_API TTBOOL TT_GetServerUsers(IN TTInstance* lpTTInstance,
                                         IN OUT User* lpUsers,
                                         IN OUT INT32* lpnHowMany)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    if(lpnHowMany == nullptr)
        return FALSE;

    set<int> userids;
    clientnode->GetUsers(userids);
    if(lpUsers == nullptr)
    {
        *lpnHowMany = static_cast<INT32>(userids.size());
        return TRUE;
    }
    auto ite = userids.begin();
    int i = 0;
    while(ite != userids.end() && i < *lpnHowMany)
    {
        clientuser_t const user = clientnode->GetUser(*ite);
        TTASSERT(user);
        if(user)
            Convert(*user, lpUsers[i++]);
        ite++;
    }
    *lpnHowMany = i;
    return TRUE;
}


TEAMTALKDLL_API INT32 TT_GetRootChannelID(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, 0);

    clientchannel_t const channel = clientnode->GetRootChannel();
    if(channel)
        return channel->GetChannelID();

    return 0;
}

TEAMTALKDLL_API INT32 TT_GetMyChannelID(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, 0);

    return clientnode->GetChannelID();
}

TEAMTALKDLL_API TTBOOL TT_GetChannel(IN TTInstance* lpTTInstance,
                                     IN INT32 nChannelID, 
                                     OUT Channel* lpChannel)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    teamtalk::ChannelProp chanprop;
    if(clientnode->GetChannelProp(nChannelID, chanprop))
    {
        return static_cast<TTBOOL>(Convert(chanprop, *lpChannel));
    }

    return FALSE;
}

TEAMTALKDLL_API TTBOOL TT_GetChannelPath(IN TTInstance* lpTTInstance,
                                         IN INT32 nChannelID, 
                                         OUT TTCHAR szChannelPath[TT_STRLEN])
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    if(szChannelPath != nullptr)
    {
        clientchannel_t const channel = clientnode->GetChannel(nChannelID);
        if(channel)
        {
            tstrsncpy(szChannelPath, channel->GetChannelPath().c_str(), TT_STRLEN);
            return TRUE;
        }
    }
    return FALSE;
}

TEAMTALKDLL_API INT32 TT_GetChannelIDFromPath(IN TTInstance* lpTTInstance,
                                              IN const TTCHAR* szChannelPath)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    if(szChannelPath != nullptr)
    {
        clientchannel_t const channel = ChangeChannel(clientnode->GetRootChannel(), 
                                                szChannelPath);
        if (channel)
            return channel->GetChannelID();
    }
    return 0;
}

TEAMTALKDLL_API TTBOOL TT_GetChannelUsers(IN TTInstance* lpTTInstance,
                                          IN INT32 nChannelID,
                                          IN OUT User* lpUsers,
                                          IN OUT INT32* lpnHowMany)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    clientchannel_t const chan = clientnode->GetChannel(nChannelID);
    if(!chan)
        return FALSE;

    if(lpUsers == nullptr)
    {
        if(lpnHowMany != nullptr)
        {
            *lpnHowMany = chan->GetUsersCount();
            return TRUE;
        }
        return FALSE;
    }

    if(lpnHowMany == nullptr)
        return FALSE;

    int const less = (chan->GetUsersCount()>*lpnHowMany)?*lpnHowMany:chan->GetUsersCount();
    const ClientChannel::users_t& users = chan->GetUsers();
    for(int i=0;i<less;i++)
        Convert(*users[i], lpUsers[i]);
    *lpnHowMany = less;

    return TRUE;
}

TEAMTALKDLL_API TTBOOL TT_SetUserMediaStorageDir(IN TTInstance* lpTTInstance,
                                                IN INT32 nUserID,
                                                IN const TTCHAR* szFolderPath,
                                                IN const TTCHAR* szFileNameVars,
                                                IN AudioFileFormat uAFF)
{
    return TT_SetUserMediaStorageDirEx(lpTTInstance, nUserID, szFolderPath, szFileNameVars, uAFF, 0);
}

TEAMTALKDLL_API TTBOOL TT_SetUserMediaStorageDirEx(IN TTInstance* lpTTInstance,
                                                 IN INT32 nUserID,
                                                 IN const TTCHAR* szFolderPath,
                                                 IN const TTCHAR* szFileNameVars,
                                                 IN AudioFileFormat uAFF,
                                                 IN INT32 nStopRecordingExtraDelayMSec)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    clientuser_t const user = clientnode->GetUser(nUserID, TRUE);
    if (user)
    {
        if(szFolderPath == nullptr)
            szFolderPath = TTEXT("");
        if(szFileNameVars == nullptr)
            szFileNameVars = TTEXT("");

        user->SetAudioFolder(szFolderPath);
        user->SetAudioFileVariables(szFileNameVars);
        user->SetAudioFileFormat(static_cast<teamtalk::AudioFileFormat>(uAFF));
        user->SetRecordingCloseExtraDelay(nStopRecordingExtraDelayMSec);
        return TRUE;
    }

    return FALSE;
}

TEAMTALKDLL_API TTBOOL TT_SetUserAudioStreamBufferSize(IN TTInstance* lpTTInstance,
                                                       IN INT32 nUserID,
                                                       IN StreamTypes uStreamType,
                                                       IN INT32 nMSec)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    clientuser_t const user = clientnode->GetUser(nUserID);
    if(user)
    {
        user->SetAudioStreamBufferSize(static_cast<teamtalk::StreamType>(uStreamType), nMSec);
        return TRUE;
    }
    return FALSE;
}

TEAMTALKDLL_API AudioBlock* TT_AcquireUserAudioBlock(IN TTInstance* lpTTInstance,
                                                     IN StreamTypes uStreamTypes,
                                                     IN INT32 nUserID)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, nullptr);

    auto inst = GetClient(lpTTInstance);
    if (!inst)
        return nullptr;

    auto mb = clientnode->GetAudioContainer().AcquireAudioFrame(nUserID, uStreamTypes);
    if (mb == nullptr)
        return nullptr;

    media::AudioFrame const frm(mb.get());
    
    AudioBlock* lpAudioBlock = inst->PushAudioBlock(std::move(mb));
    lpAudioBlock->nStreamID = frm.streamid;
    lpAudioBlock->nSampleRate = frm.inputfmt.samplerate;
    lpAudioBlock->nChannels = frm.inputfmt.channels;
    lpAudioBlock->lpRawAudio = frm.input_buffer;
    lpAudioBlock->nSamples = frm.input_samples;
    lpAudioBlock->uSampleIndex = frm.sample_no;
    lpAudioBlock->uStreamTypes = frm.userdata;

    return lpAudioBlock;
}

TEAMTALKDLL_API TTBOOL TT_ReleaseUserAudioBlock(IN TTInstance* lpTTInstance,
                                                IN AudioBlock* lpAudioBlock)
{
    auto inst = GetClient(lpTTInstance);
    if (!inst)
        return FALSE;

    return static_cast<TTBOOL>(inst->RemoveAudioBlock(lpAudioBlock));
}

TEAMTALKDLL_API TTBOOL TT_GetUser(IN TTInstance* lpTTInstance,
                                  IN INT32 nUserID, 
                                  OUT User* lpUser )
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    if(lpUser == nullptr)
        return FALSE;

    clientuser_t const user = clientnode->GetUser(nUserID);
    if(!user)
        return FALSE;

    Convert(*user, *lpUser);

    return TRUE;
}

TEAMTALKDLL_API TTBOOL TT_GetUserStatistics(IN TTInstance* lpTTInstance,
                                            IN INT32 nUserID, 
                                            OUT UserStatistics* lpUserStatistics)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    clientuser_t const user = clientnode->GetUser(nUserID);
    if((lpUserStatistics == nullptr) || !user)
        return FALSE;
    Convert(user->GetStatistics(), *lpUserStatistics);
    return TRUE;
}

TEAMTALKDLL_API TTBOOL TT_GetUserByUsername(IN TTInstance* lpTTInstance,
                                            IN const TTCHAR* szUsername, 
                                            OUT User* lpUser)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    if((szUsername == nullptr) || (lpUser == nullptr))
        return FALSE;

    clientuser_t const user = clientnode->GetUserByUsername(szUsername);
    if(user.get() != nullptr)
        return TT_GetUser(lpTTInstance, user->GetUserID(), lpUser);
    return FALSE;
}

TEAMTALKDLL_API TTBOOL TT_IsChannelOperator(IN TTInstance* lpTTInstance,
                                            IN INT32 nUserID, 
                                            IN INT32 nChannelID)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    clientchannel_t const chan = clientnode->GetChannel(nChannelID);
    if(chan)
        return static_cast<TTBOOL>(chan->IsOperator(nUserID));

    return FALSE;
}

TEAMTALKDLL_API TTBOOL TT_GetServerChannels(IN TTInstance* lpTTInstance,
                                            IN OUT Channel* lpChannels,
                                            IN OUT INT32* lpnHowMany)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    if(lpnHowMany == nullptr)
        return FALSE;

    std::vector<teamtalk::ChannelProp> result;

    clientchannel_t chan = clientnode->GetRootChannel();
    if (chan)
    {
        queue<clientchannel_t> channels;
        channels.push(chan);
        while(!channels.empty())
        {
            chan = channels.front();
            channels.pop();
            result.push_back(chan->GetChannelProp());
            ClientChannel::channels_t subs = chan->GetSubChannels();
            for(const auto & sub : subs)
                channels.push(sub);
        }
    }

    if(lpChannels == nullptr)
    {
        *lpnHowMany = static_cast<INT32>(result.size());
    }
    else
    {
        int const nMin = std::cmp_less(*lpnHowMany ,result.size())? *lpnHowMany : static_cast<INT32>(result.size());
        *lpnHowMany = nMin;
        for(int i=0;i<nMin;i++)
            Convert(result[i], lpChannels[i]);
    }
    return TRUE;
}

TEAMTALKDLL_API INT32 TT_GetMyUserID(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);
    return clientnode->GetUserID();
}

TEAMTALKDLL_API TTBOOL TT_GetMyUserAccount(IN TTInstance* lpTTInstance,
                                           OUT UserAccount* lpUserAccount)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    if(lpUserAccount == nullptr)
        return FALSE;

    const teamtalk::UserAccount& account = clientnode->GetMyUserAccount();
    Convert(account, *lpUserAccount);

    return TRUE;
}

TEAMTALKDLL_API UserRights TT_GetMyUserRights(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    const teamtalk::UserAccount& account = clientnode->GetMyUserAccount();
    return account.userrights;
}


TEAMTALKDLL_API UserTypes TT_GetMyUserType(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, USERTYPE_NONE);
    const teamtalk::UserAccount& account = clientnode->GetMyUserAccount();
    return account.usertype;
}

TEAMTALKDLL_API INT32 TT_GetMyUserData(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, 0);
    const teamtalk::UserAccount& account = clientnode->GetMyUserAccount();
    return account.userdata;
}

TEAMTALKDLL_API TTBOOL TT_SetUserVolume(IN TTInstance* lpTTInstance,
                                        IN INT32 nUserID, 
                                        IN StreamType nStreamType,
                                        IN INT32 nVolume)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    nVolume = std::max(nVolume, static_cast<INT32>(SOUND_VOLUME_MIN));
    nVolume = std::min(nVolume, static_cast<INT32>(SOUND_VOLUME_MAX));

    clientuser_t const user = clientnode->GetUser(nUserID);
    if (user)
    {
        user->SetVolume(static_cast<teamtalk::StreamType>(nStreamType), nVolume);
        return TRUE;
    }
    return FALSE;
}

TEAMTALKDLL_API TTBOOL TT_SetUserMute(IN TTInstance* lpTTInstance,
                                      IN INT32 nUserID, 
                                      IN StreamType nStreamType,
                                      IN TTBOOL bMute)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    clientuser_t const user = clientnode->GetUser(nUserID);
    if (user)
    {
        user->SetMute(static_cast<teamtalk::StreamType>(nStreamType), bMute != 0);
        return TRUE;
    }
    return FALSE;
}

TEAMTALKDLL_API TTBOOL TT_SetUserStoppedPlaybackDelay(IN TTInstance* lpTTInstance,
                                                      IN INT32 nUserID, 
                                                      IN StreamType nStreamType,
                                                      IN INT32 nDelayMSec)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    clientuser_t const user = clientnode->GetUser(nUserID);
    if (user)
    {
        user->SetPlaybackStoppedDelay(static_cast<teamtalk::StreamType>(nStreamType), nDelayMSec);
        return TRUE;
    }
    return FALSE;
}

TEAMTALKDLL_API TTBOOL TT_SetUserJitterControl(IN TTInstance* lpTTInstance,
                                               IN INT32 nUserID,
                                               IN StreamType nStreamType,
                                               IN const JitterConfig* lpJitterConfig)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    clientuser_t const user = clientnode->GetUser(nUserID);
    if (user)
    {
        teamtalk::JitterControlConfig config = {};

        if (lpJitterConfig != nullptr)
        {
            Convert(*lpJitterConfig, config);
        }
        user->SetJitterControl(static_cast<teamtalk::StreamType>(nStreamType), config);
        return TRUE;
    }
    return FALSE;

}

TEAMTALKDLL_API TTBOOL TT_GetUserJitterControl(IN TTInstance* lpTTInstance,
                                                IN INT32 nUserID,
                                                IN StreamType nStreamType,
                                                IN JitterConfig* lpJitterConfig)
{
    if (lpJitterConfig == nullptr)
        return FALSE;

    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    clientuser_t const user = clientnode->GetUser(nUserID);
    if (user)
    {
        teamtalk::JitterControlConfig config = {};
        if (!user->GetJitterControl(static_cast<teamtalk::StreamType>(nStreamType), config))
        {
            return FALSE;
        }

        Convert(config, *lpJitterConfig);
        return TRUE;
    }
    return FALSE;

}

/// Set the position of a user
TEAMTALKDLL_API TTBOOL TT_SetUserPosition(IN TTInstance* lpTTInstance,
                                          IN INT32 nUserID, 
                                          IN StreamType nStreamType,
                                          IN float x, 
                                          IN float y, 
                                          IN float z)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    clientuser_t const user = clientnode->GetUser(nUserID);
    if (user)
    {
        user->SetPosition(static_cast<teamtalk::StreamType>(nStreamType), x, y, z);
        return TRUE;
    }
    return FALSE;
}

TEAMTALKDLL_API TTBOOL TT_SetUserStereo(IN TTInstance* lpTTInstance,
                                        IN INT32 nUserID,
                                        IN StreamType nStreamType,
                                        IN TTBOOL bLeftSpeaker, 
                                        IN TTBOOL bRightSpeaker)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    clientuser_t const user = clientnode->GetUser(nUserID);
    if (user)
    {
        user->SetStereo(static_cast<teamtalk::StreamType>(nStreamType), bLeftSpeaker != 0, bRightSpeaker != 0);
        return TRUE;
    }

    return FALSE;
}

TEAMTALKDLL_API TTBOOL TT_StartStreamingMediaFileToChannel(IN TTInstance* lpTTInstance,
                                                           IN const TTCHAR* szMediaFilePath,
                                                           IN const VideoCodec* lpVideoCodec)
{
    MediaFilePlayback mfp = {};
    mfp.uOffsetMSec = TT_MEDIAPLAYBACK_OFFSET_IGNORE;
    return TT_StartStreamingMediaFileToChannelEx(lpTTInstance, szMediaFilePath, &mfp, lpVideoCodec);
}

TEAMTALKDLL_API TTBOOL TT_StartStreamingMediaFileToChannelEx(IN TTInstance* lpTTInstance,
                                                             IN const TTCHAR* szMediaFilePath,
                                                             IN const MediaFilePlayback* lpMediaFilePlayback,
                                                             IN const VideoCodec* lpVideoCodec)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    if((szMediaFilePath == nullptr) || (lpMediaFilePlayback == nullptr))
        return FALSE;

    teamtalk::AudioPreprocessor preprocessor;
    Convert(lpMediaFilePlayback->audioPreprocessor, preprocessor);

    teamtalk::VideoCodec vid_codec;
    if (lpVideoCodec != nullptr)
        Convert(*lpVideoCodec, vid_codec);

    return static_cast<TTBOOL>(clientnode->StartStreamingMediaFile(szMediaFilePath, lpMediaFilePlayback->uOffsetMSec,
                                               lpMediaFilePlayback->bPaused != 0, preprocessor, vid_codec));
}

TEAMTALKDLL_API TTBOOL TT_UpdateStreamingMediaFileToChannel(IN TTInstance* lpTTInstance,
                                                            IN const MediaFilePlayback* lpMediaFilePlayback,
                                                            IN const VideoCodec* lpVideoCodec)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    if (lpMediaFilePlayback == nullptr)
        return FALSE;

    teamtalk::AudioPreprocessor preprocessor;
    Convert(lpMediaFilePlayback->audioPreprocessor, preprocessor);

    teamtalk::VideoCodec vid_codec;
    if (lpVideoCodec != nullptr)
        Convert(*lpVideoCodec, vid_codec);

    return static_cast<TTBOOL>(clientnode->UpdateStreamingMediaFile(lpMediaFilePlayback->uOffsetMSec,
                                                lpMediaFilePlayback->bPaused != 0,
                                                preprocessor, vid_codec));
}

TEAMTALKDLL_API TTBOOL TT_GetMediaAudioInputFormat(IN TTInstance* lpTTInstance,
                                                   OUT AudioFormat* lpAudioFormat)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    media::AudioFormat const fmt = clientnode->GetMediaAudioInputFormat();
    if (!lpAudioFormat || !fmt.IsValid())
        return FALSE;

    lpAudioFormat->nAudioFmt = AFF_WAVE_FORMAT;
    lpAudioFormat->nSampleRate = fmt.samplerate;
    lpAudioFormat->nChannels = fmt.channels;
    return TRUE;
}

TEAMTALKDLL_API TTBOOL TT_InsertMediaAudioBlock(IN TTInstance* lpTTInstance,
                                                IN const AudioBlock* lpAudioBlock)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    if (!lpAudioBlock)
        return static_cast<TTBOOL>(clientnode->QueueMediaAudioInput(media::AudioFrame()));

    if (!lpAudioBlock->lpRawAudio || lpAudioBlock->nSamples <= 0 ||
        lpAudioBlock->nSamples > lpAudioBlock->nSampleRate)
        return FALSE;

    media::AudioFrame const frm(media::AudioFormat(lpAudioBlock->nSampleRate, lpAudioBlock->nChannels),
                                static_cast<short*>(lpAudioBlock->lpRawAudio), lpAudioBlock->nSamples);
    return static_cast<TTBOOL>(clientnode->QueueMediaAudioInput(frm));
}

TEAMTALKDLL_API TTBOOL TT_StopStreamingMediaFileToChannel(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);
    clientnode->StopStreamingMediaFile();
    return TRUE;
}

TEAMTALKDLL_API INT32 TT_InitLocalPlayback(IN TTInstance* lpTTInstance,
                                           IN const TTCHAR* szMediaFilePath,
                                           IN const MediaFilePlayback* lpMediaFilePlayback)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, 0);

    teamtalk::AudioPreprocessor preprocessor;
    Convert(lpMediaFilePlayback->audioPreprocessor, preprocessor);

    return clientnode->InitMediaPlayback(szMediaFilePath, lpMediaFilePlayback->uOffsetMSec, 
                                          lpMediaFilePlayback->bPaused != 0, preprocessor);
}

TEAMTALKDLL_API TTBOOL TT_UpdateLocalPlayback(IN TTInstance* lpTTInstance,
                                              IN INT32 nPlaybackSessionID,
                                              IN const MediaFilePlayback* lpMediaFilePlayback)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    teamtalk::AudioPreprocessor preprocessor;
    Convert(lpMediaFilePlayback->audioPreprocessor, preprocessor);

    return static_cast<TTBOOL>(clientnode->UpdateMediaPlayback(nPlaybackSessionID, lpMediaFilePlayback->uOffsetMSec,
                                            lpMediaFilePlayback->bPaused != 0, preprocessor));
}

TEAMTALKDLL_API TTBOOL TT_StopLocalPlayback(IN TTInstance* lpTTInstance,
                                            IN INT32 nPlaybackSessionID)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    return static_cast<TTBOOL>(clientnode->StopMediaPlayback(nPlaybackSessionID));
}

TEAMTALKDLL_API TTBOOL TT_GetMediaFileInfo(IN const TTCHAR* szMediaFilePath,
                                           OUT MediaFileInfo* lpMediaFileInfo)
{
    if((szMediaFilePath == nullptr) || (lpMediaFileInfo == nullptr))
        return FALSE;

    MediaFileProp prop;
    if(GetMediaFileProp(szMediaFilePath, prop))
    {
        Convert(prop, *lpMediaFileInfo);
        return TRUE;
    }
    return FALSE;
}

TEAMTALKDLL_API VideoFrame* TT_AcquireUserMediaVideoFrame(IN TTInstance* lpTTInstance,
                                                          IN INT32 nUserID)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    auto inst = GetClient(lpTTInstance);
    if (!inst)
        return nullptr;

    clientuser_t const user = clientnode->GetUser(nUserID);
    if (!user)
        return nullptr;

    auto mb = user->GetVideoFileFrame(g);
    if(mb == nullptr)
        return nullptr;

    auto* frm = VideoFrameFromMsgBlock(*mb);
    VideoFrame* lpVideoFrame = inst->PushVideoFrame(std::move(mb));
    if(lpVideoFrame != nullptr)
    {
        Convert(*frm, *lpVideoFrame);
        return lpVideoFrame;
    }
    //else 'mb' is deleted by PushVideoFrame()
    return nullptr;
}

TEAMTALKDLL_API TTBOOL TT_ReleaseUserMediaVideoFrame(IN TTInstance* lpTTInstance,
                                                     IN VideoFrame* lpVideoFrame)
{
    if(lpVideoFrame == nullptr)
        return FALSE;

    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    auto inst = GetClient(lpTTInstance);
    if (!inst)
        return FALSE;

    return static_cast<TTBOOL>(inst->RemoveVideoFrame(lpVideoFrame));
}

static int ConvertBitmap(const DesktopWindow& src_wnd, BitmapFormat outputFormat,
                  vector<char>& in_out_bmp, vector<char>& optional_out_bmp)
{
    size_t bmp_size = -1;
    switch(src_wnd.bmpFormat) //src format
    {
    default :
        assert(0);
        return -1;
    case BMP_RGB8_PALETTE :
    {
        teamtalk::DesktopSession const src_session = 
            teamtalk::MakeDesktopSession(
                src_wnd.nWidth, src_wnd.nHeight, teamtalk::BMP_RGB8_PALETTE, 
                src_wnd.nBytesPerLine);

        switch(outputFormat)
        {
        case BMP_NONE :
            return -1;
        case BMP_RGB8_PALETTE : //BMP_RGB8_PALETTE -> BMP_RGB8_PALETTE
        case BMP_RGB16_555 : //BMP_RGB8_PALETTE -> BMP_RGB16_555
        case BMP_RGB24 : //BMP_RGB8_PALETTE -> BMP_RGB24
        case BMP_RGB32 : //BMP_RGB8_PALETTE -> BMP_RGB32
        {
            teamtalk::DesktopSession const dst_session = 
                teamtalk::MakeDesktopSession(src_wnd.nWidth,
                                             src_wnd.nHeight, 
                                             static_cast<teamtalk::RGBMode>(outputFormat));
            if(src_session.GetBitmapSize() != dst_session.GetBitmapSize())
            {
                optional_out_bmp.resize(dst_session.GetBitmapSize());
                size_t const bmp_write = teamtalk::ConvertBitmap(in_out_bmp,
                                                           src_session, 
                                                           optional_out_bmp, 
                                                           dst_session);
                TTASSERT(optional_out_bmp.size() == bmp_write);
                bmp_size = static_cast<INT32>(optional_out_bmp.size());
            }
            else
            {
                TTASSERT(static_cast<size_t>(src_session.GetBitmapSize()) == in_out_bmp.size());
                bmp_size = static_cast<INT32>(in_out_bmp.size());
            }
        }
        break;
        }
    }
    break;
    case BMP_RGB16_555 :
    {
        teamtalk::DesktopSession const src_session = 
            teamtalk::MakeDesktopSession(
                src_wnd.nWidth, src_wnd.nHeight, teamtalk::BMP_RGB16_555, 
                src_wnd.nBytesPerLine);

        switch(outputFormat)
        {
        case BMP_RGB8_PALETTE : //RGB16 -> BMP_RGB8_PALETTE
        case BMP_RGB16_555 :  //RGB16 -> RGB16
        {
            teamtalk::DesktopSession const dst_session = 
                teamtalk::MakeDesktopSession(src_wnd.nWidth,
                                             src_wnd.nHeight, 
                                             static_cast<teamtalk::RGBMode>(outputFormat));
            if(src_session.GetBitmapSize() != dst_session.GetBitmapSize())
            {
                optional_out_bmp.resize(dst_session.GetBitmapSize());
                size_t const bmp_write = teamtalk::ConvertBitmap(in_out_bmp,
                                                           src_session, 
                                                           optional_out_bmp, 
                                                           dst_session);
                TTASSERT(optional_out_bmp.size() == bmp_write);
                bmp_size = static_cast<INT32>(optional_out_bmp.size());
            }
            else
            {
                TTASSERT(static_cast<size_t>(src_session.GetBitmapSize()) == in_out_bmp.size());
                bmp_size = static_cast<INT32>(in_out_bmp.size());
            }
        }
        break;
        case BMP_RGB24 : //RGB16 -> RGB24
        case BMP_RGB32 : //RGB16 -> RGB32
        {
            teamtalk::DesktopSession const dst_session = 
                teamtalk::MakeDesktopSession(src_wnd.nWidth,
                                             src_wnd.nHeight, 
                                             static_cast<teamtalk::RGBMode>(outputFormat));
            optional_out_bmp.resize(dst_session.GetBitmapSize());
            size_t const bmp_write = teamtalk::ConvertBitmap(in_out_bmp, 
                                                       src_session, 
                                                       optional_out_bmp, 
                                                       dst_session);
            TTASSERT(optional_out_bmp.size() == bmp_write);
            bmp_size = static_cast<INT32>(optional_out_bmp.size());
        }
        break;
        default :
            return -1;
        }
    }
    break;
    case BMP_RGB24 :
    {
        teamtalk::DesktopSession const src_session = 
            teamtalk::MakeDesktopSession(src_wnd.nWidth,
                                         src_wnd.nHeight, 
                                         teamtalk::BMP_RGB24,
                                         src_wnd.nBytesPerLine);
        switch(outputFormat)
        {
        case BMP_RGB8_PALETTE :  //RGB24 -> BMP_RGB8_PALETTE
        case BMP_RGB16_555 : //RGB24 -> RGB16
        {
            teamtalk::DesktopSession const dst_session = 
                teamtalk::MakeDesktopSession(src_wnd.nWidth,
                                             src_wnd.nHeight,
                                             static_cast<teamtalk::RGBMode>(outputFormat));

            size_t const bmp_write = teamtalk::ConvertBitmap(in_out_bmp,
                                                       src_session,
                                                       in_out_bmp,
                                                       dst_session);
            TTASSERT(std::cmp_equal(dst_session.GetBitmapSize(), bmp_write));

            in_out_bmp.resize(dst_session.GetBitmapSize());
            bmp_size = static_cast<INT32>(in_out_bmp.size());
        }
        break;
        case BMP_RGB24 : //RGB24 -> RGB24
        {
            teamtalk::DesktopSession const dst_session = 
                teamtalk::MakeDesktopSession(src_wnd.nWidth,
                                             src_wnd.nHeight, 
                                             teamtalk::BMP_RGB24);
            if(src_session.GetBitmapSize() != dst_session.GetBitmapSize())
            {
                optional_out_bmp.resize(dst_session.GetBitmapSize());
                size_t const bmp_write = teamtalk::ConvertBitmap(in_out_bmp,
                                                           src_session, 
                                                           optional_out_bmp, 
                                                           dst_session);
                TTASSERT(optional_out_bmp.size() == bmp_write);
                bmp_size = static_cast<INT32>(optional_out_bmp.size());
            }
            else
            {
                TTASSERT(static_cast<size_t>(src_session.GetBitmapSize()) == in_out_bmp.size());
                bmp_size = static_cast<INT32>(in_out_bmp.size());
            }
        }
        break;
        case BMP_RGB32 : //RGB24 -> RGB32
        {
            teamtalk::DesktopSession const dst_session = 
                teamtalk::MakeDesktopSession(src_wnd.nWidth,
                                             src_wnd.nHeight, 
                                             teamtalk::BMP_RGB32);
            optional_out_bmp.resize(dst_session.GetBitmapSize());
            size_t const bmp_write = teamtalk::ConvertBitmap(in_out_bmp, src_session, 
                                                       optional_out_bmp, 
                                                       dst_session);
            TTASSERT(std::cmp_equal(dst_session.GetBitmapSize(), bmp_write));
            bmp_size = optional_out_bmp.size();
        }
        break;
        default :
            return -1;
        }
    }
    break;
    case BMP_RGB32 :
    {
        teamtalk::DesktopSession const src_session = 
            teamtalk::MakeDesktopSession(src_wnd.nWidth,
                                         src_wnd.nHeight, 
                                         teamtalk::BMP_RGB32,
                                         src_wnd.nBytesPerLine);
        switch(outputFormat)
        {
        case BMP_RGB8_PALETTE : //RGB32 -> BMP_RGB8_PALETTE
        case BMP_RGB16_555 : //RGB32 -> RGB16
        {
            teamtalk::DesktopSession const dst_session = 
                teamtalk::MakeDesktopSession(src_wnd.nWidth,
                                             src_wnd.nHeight, 
                                             static_cast<teamtalk::RGBMode>(outputFormat));
            size_t const bmp_write = teamtalk::ConvertBitmap(in_out_bmp,
                                                       src_session, 
                                                       in_out_bmp,
                                                       dst_session);
            TTASSERT(std::cmp_equal(dst_session.GetBitmapSize(), bmp_write));

            in_out_bmp.resize(dst_session.GetBitmapSize());
            bmp_size = in_out_bmp.size();
        }
        break;
        case BMP_RGB24 : //RGB32 -> RGB24
        {
            teamtalk::DesktopSession const dst_session = 
                teamtalk::MakeDesktopSession(src_wnd.nWidth,
                                             src_wnd.nHeight, 
                                             teamtalk::BMP_RGB24);
            size_t const bmp_write = teamtalk::ConvertBitmap(in_out_bmp,
                                                       src_session, 
                                                       in_out_bmp,
                                                       dst_session);
            TTASSERT(std::cmp_equal(dst_session.GetBitmapSize(), bmp_write));

            in_out_bmp.resize(dst_session.GetBitmapSize());
            bmp_size = in_out_bmp.size();
        }
        break;
        case BMP_RGB32 : //RGB32 -> RGB32
        {
            //{///////////////////////
            //teamtalk::DesktopSession dst_session1 = 
            //    teamtalk::MakeDesktopSession(src_wnd.nWidth,
            //                                 src_wnd.nHeight, 
            //                                 teamtalk::BMP_RGB8_PALETTE);
            //    optional_out_bmp.resize(dst_session1.GetBitmapSize());
            //    size_t bmp_write = teamtalk::ConvertBitmap(in_out_bmp,
            //                                               src_session, 
            //                                               optional_out_bmp, 
            //                                               dst_session1);

            //    in_out_bmp.resize(src_session.GetBitmapSize());
            //    bmp_write = teamtalk::ConvertBitmap(optional_out_bmp,
            //                                               dst_session1, 
            //                                               in_out_bmp, 
            //                                               src_session);
            //    optional_out_bmp.clear();
            //}////////////////////////////

            teamtalk::DesktopSession const dst_session = 
                teamtalk::MakeDesktopSession(src_wnd.nWidth,
                                             src_wnd.nHeight, 
                                             teamtalk::BMP_RGB32);
            if(src_session.GetBitmapSize() != dst_session.GetBitmapSize())
            {
                optional_out_bmp.resize(dst_session.GetBitmapSize());
                size_t const bmp_write = teamtalk::ConvertBitmap(in_out_bmp,
                                                           src_session, 
                                                           optional_out_bmp, 
                                                           dst_session);
                TTASSERT(optional_out_bmp.size() == bmp_write);
                bmp_size = optional_out_bmp.size();
            }
            else
            {
                TTASSERT(static_cast<size_t>(src_session.GetBitmapSize()) == in_out_bmp.size());
                bmp_size = in_out_bmp.size();
            }
        }
        break;
        default :
            return -1;
        }
    }
    }

    return static_cast<int>(bmp_size);
}

TEAMTALKDLL_API INT32 TT_SendDesktopWindow(IN TTInstance* lpTTInstance,
                                           IN const DesktopWindow* lpDesktopWindow,
                                           IN BitmapFormat nConvertBmpFormat)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);

    if(lpDesktopWindow == nullptr)
        return -1;

    teamtalk::DesktopSession const src_session = 
        teamtalk::MakeDesktopSession(lpDesktopWindow->nWidth, 
                                     lpDesktopWindow->nHeight, 
                                     static_cast<teamtalk::RGBMode>(lpDesktopWindow->bmpFormat),
                                     lpDesktopWindow->nBytesPerLine);

    MYTRACE_COND(src_session.GetBitmapSize() != lpDesktopWindow->nFrameBufferSize,
                 TTEXT("Rejected bitmap due to invalid size\n"));
    if(src_session.GetBitmapSize() != lpDesktopWindow->nFrameBufferSize)
        return -1;

    BitmapFormat destBmpFmt = lpDesktopWindow->bmpFormat;
    if(nConvertBmpFormat != BMP_NONE)
        destBmpFmt = nConvertBmpFormat;

    teamtalk::DesktopSession const dst_session = 
        teamtalk::MakeDesktopSession(lpDesktopWindow->nWidth, 
                                     lpDesktopWindow->nHeight, 
                                     static_cast<teamtalk::RGBMode>(destBmpFmt));

    if(src_session.GetBitmapSize() == dst_session.GetBitmapSize())
        return clientnode->SendDesktopWindow(lpDesktopWindow->nWidth, 
                                              lpDesktopWindow->nHeight, 
                                              static_cast<teamtalk::RGBMode>(lpDesktopWindow->bmpFormat),
                                              static_cast<teamtalk::DesktopProtocol>(lpDesktopWindow->nProtocol),
                                              reinterpret_cast<const char*>(lpDesktopWindow->frameBuffer),
                                              lpDesktopWindow->nFrameBufferSize);
    
    MYTRACE(TTEXT("Warning: slow conversion of bitmap\n"));
    //FIXME: very inefficient!
    vector<char> buf;
    vector<char> tmp_buf;
    const char* ptr = reinterpret_cast<const char*>(lpDesktopWindow->frameBuffer);
    buf.assign(ptr, ptr + lpDesktopWindow->nFrameBufferSize);
    if(ConvertBitmap(*lpDesktopWindow, destBmpFmt, buf, tmp_buf) <= 0)
        return -1;

    if(static_cast<unsigned int>(!tmp_buf.empty()) != 0u)
        return clientnode->SendDesktopWindow(dst_session.GetWidth(),
                                             dst_session.GetHeight(),
                                             dst_session.GetRGBMode(),
                                             static_cast<teamtalk::DesktopProtocol>(lpDesktopWindow->nProtocol),
                                             tmp_buf.data(), static_cast<int>(tmp_buf.size()));
    return clientnode->SendDesktopWindow(dst_session.GetWidth(),
                                         dst_session.GetHeight(),
                                         dst_session.GetRGBMode(),
                                         static_cast<teamtalk::DesktopProtocol>(lpDesktopWindow->nProtocol),
                                         buf.data(), static_cast<int>(buf.size()));
}

TEAMTALKDLL_API TTBOOL TT_CloseDesktopWindow(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    return static_cast<TTBOOL>(clientnode->CloseDesktopWindow());
}

TEAMTALKDLL_API unsigned char* TT_Palette_GetColorTable(IN BitmapFormat nBmpPalette,
                                                        IN INT32 nIndex)
{


    switch(nBmpPalette)
    {
    case BMP_RGB8_PALETTE :
        if(nIndex<0 || nIndex >= 256)
            return nullptr;
        return BMPPalette::Instance()->m_rgb8_palette[nIndex].data();
    default :
        return nullptr;
    }
}

#ifdef WIN32

TEAMTALKDLL_API HWND TT_Windows_GetDesktopActiveHWND(void)
{
    HWND hWnd = GetForegroundWindow();
    return hWnd;
}

TEAMTALKDLL_API HWND TT_Windows_GetDesktopHWND(void)
{
    return GetDesktopWindow();
}

struct CheckWindow
{
    HWND hWnd;
    int nIndex;
};

static BOOL CALLBACK CheckWindowTitle( HWND hwnd, LPARAM lParam )
{
    if(IsWindowVisible(hwnd) == 0)
        return TRUE;

    auto* lpWindow = reinterpret_cast<CheckWindow*>(lParam);
    if((lpWindow->nIndex--) != 0)
        return TRUE;

    lpWindow->hWnd = hwnd;
    return FALSE;
}

TEAMTALKDLL_API TTBOOL TT_Windows_GetDesktopWindowHWND(IN INT32 nIndex,
                                                       OUT HWND* lpHWnd)
{
    CheckWindow wnd;
    wnd.hWnd = nullptr;
    wnd.nIndex = nIndex;

    EnumWindows(reinterpret_cast<WNDENUMPROC>(CheckWindowTitle), reinterpret_cast<LPARAM>(&wnd));
    if (wnd.hWnd != 0 && lpHWnd != nullptr)
        *lpHWnd = wnd.hWnd;
    
    return static_cast<TTBOOL>(wnd.hWnd != nullptr);
}

TEAMTALKDLL_API TTBOOL TT_Windows_GetWindow(IN HWND hWnd,
                                            OUT ShareWindow* lpShareWindow)
{
    if(lpShareWindow == nullptr)
        return FALSE;

    RECT r;
    if(::GetWindowRect(hWnd, &r) != 0)
    {
        lpShareWindow->hWnd = hWnd;
        GetWindowText(hWnd, lpShareWindow->szWindowTitle, TT_STRLEN);
        lpShareWindow->nWndX = r.left;
        lpShareWindow->nWndY = r.top;
        lpShareWindow->nWidth = r.right-r.left;
        lpShareWindow->nHeight = r.bottom - r.top;
        return TRUE;
    }
    return FALSE;
}

TEAMTALKDLL_API INT32 TT_SendDesktopWindowFromHWND(IN TTInstance* lpTTInstance,
                                                   IN HWND hWnd, 
                                                   IN BitmapFormat nBitmapFormat,
                                                   IN DesktopProtocol nDesktopProtocol)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    if (hWnd == nullptr)
        return -1;

    RECT r = {};
    if (hWnd == ::GetDesktopWindow())
    {
        int const vx = ::GetSystemMetrics(SM_XVIRTUALSCREEN);
        int const vy = ::GetSystemMetrics(SM_YVIRTUALSCREEN);
        int const vw = ::GetSystemMetrics(SM_CXVIRTUALSCREEN);
        int const vh = ::GetSystemMetrics(SM_CYVIRTUALSCREEN);
        if (vw > 0 && vh > 0)
        {
            r.left = vx;
            r.top = vy;
            r.right = vx + vw;
            r.bottom = vy + vh;
        }
        else if (::GetWindowRect(hWnd, &r) == 0)
        {
            return -1;
        }
    }
    else if (::GetWindowRect(hWnd, &r) == 0)
    {
        return -1;
    }

    int const nX = r.left;
    int const nY = r.top;
    int const nWidth = r.right - r.left;
    int const nHeight = r.bottom - r.top;

    if (nWidth <= 0 || nHeight <= 0)
        return -1;

    // GetDC(nullptr) retrieves the virtual-screen DC spanning all monitors
    // (including negative coordinates on secondary displays).
    HDC hDC = ::GetDC(nullptr);
    if (hDC == nullptr)
        return -1;

    HDC hMemDC = ::CreateCompatibleDC(hDC);
    if (hMemDC == nullptr)
    {
        ::ReleaseDC(nullptr, hDC);
        return -1;
    }

    HBITMAP hBitmap = ::CreateCompatibleBitmap(hDC, nWidth, nHeight);
    if (hBitmap == nullptr)
    {
        ::DeleteDC(hMemDC);
        ::ReleaseDC(nullptr, hDC);
        return -1;
    }

    HGDIOBJ hObj = ::SelectObject(hMemDC, hBitmap);
    BOOL const blt_ok = ::BitBlt(hMemDC, 0, 0, nWidth, nHeight, hDC, nX, nY, SRCCOPY);
    ::SelectObject(hMemDC, hObj);

    BITMAPINFO bmpinfo = {};
    bmpinfo.bmiHeader.biSize = sizeof(bmpinfo.bmiHeader);
    bmpinfo.bmiHeader.biBitCount = 0;

    std::vector<char> buf;
    int ret = 0;
    if (blt_ok != FALSE)
    {
        ret = ::GetDIBits(hMemDC, hBitmap, 0, 0, nullptr, &bmpinfo, DIB_RGB_COLORS);
        if (ret != 0)
        {
            buf.resize(bmpinfo.bmiHeader.biSizeImage);

            bmpinfo.bmiHeader.biCompression = 0;
            bmpinfo.bmiHeader.biHeight *= -1;

            ret = ::GetDIBits(hMemDC, hBitmap, 0, bmpinfo.bmiHeader.biHeight * -1, buf.data(), &bmpinfo, DIB_RGB_COLORS);
            bmpinfo.bmiHeader.biHeight *= -1;
        }
    }

    BOOL b = ::DeleteObject(hBitmap);
    assert(b);
    b = ::DeleteDC(hMemDC);
    assert(b);
    int const rel = ::ReleaseDC(nullptr, hDC);
    assert(rel == 1);
    if (blt_ok == FALSE || ret == 0)
        return -1;

    teamtalk::RGBMode bmp_mode = teamtalk::BMP_NONE;
    const char* bmp_ptr = nullptr;
    int bmp_size = 0;

    vector<char> tmp_bmp_buf;

    DesktopWindow src_wnd = {};
    switch(bmpinfo.bmiHeader.biBitCount)
    {
    case 16 : 
        src_wnd.bmpFormat = BMP_RGB16_555;
        break;
    case 24 : 
        src_wnd.bmpFormat = BMP_RGB24;
        break;
    case 32 : 
        src_wnd.bmpFormat = BMP_RGB32;
        break;
    default :
        return -1;
    }

    src_wnd.frameBuffer = buf.data();
    src_wnd.nFrameBufferSize = static_cast<int>(buf.size());
    src_wnd.nWidth = bmpinfo.bmiHeader.biWidth;
    src_wnd.nHeight = bmpinfo.bmiHeader.biHeight;
    src_wnd.nProtocol = nDesktopProtocol;

    return TT_SendDesktopWindow(lpTTInstance, &src_wnd, nBitmapFormat);
}

TEAMTALKDLL_API TTBOOL TT_PaintDesktopWindow(IN TTInstance* lpTTInstance,
                                             IN INT32 nUserID,
                                             IN HDC hDC,
                                             IN INT32 XDest,
                                             IN INT32 YDest,
                                             IN INT32 nDestWidth,
                                             IN INT32 nDestHeight)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    clientuser_t user = clientnode->GetUser(nUserID);
    if (!user || !user->GetDesktopSession())
        return FALSE;

    desktop_viewer_t viewer = user->GetDesktopSession();

    return TT_PaintDesktopWindowEx(lpTTInstance, nUserID, hDC, XDest, YDest, 
                                   nDestWidth, nDestHeight, 0, 0,
                                   viewer->GetWidth(), viewer->GetHeight());
}

struct MYBITMAPINFO
{
    BITMAPINFOHEADER    bmiHeader;
    std::array<RGBQUAD, 256> bmiColors;
};

TEAMTALKDLL_API TTBOOL TT_PaintDesktopWindowEx(IN TTInstance* lpTTInstance,
                                               IN INT32 nUserID,
                                               IN HDC hDC,
                                               IN INT32 XDest,
                                               IN INT32 YDest,
                                               IN INT32 nDestWidth,
                                               IN INT32 nDestHeight,
                                               IN INT32 XSrc,
                                               IN INT32 YSrc,
                                               IN INT32 nSrcWidth,
                                               IN INT32 nSrcHeight)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    clientuser_t user = clientnode->GetUser(nUserID);
    teamtalk::DesktopWindow wnd;
    if (!user || !user->GetDesktopSession())
        return FALSE;

    desktop_viewer_t viewer = user->GetDesktopSession();

    if(XSrc + nSrcWidth > viewer->GetWidth() || YSrc + nSrcHeight > viewer->GetHeight())
        return FALSE;

    BITMAPINFOHEADER bmh = {};
    MYBITMAPINFO bmi = {};
    bmh.biSize = sizeof(bmh);
    bmh.biWidth = viewer->GetWidth();
    bmh.biHeight = viewer->GetHeight()*-1; //flip image
    bmh.biPlanes = 1;
    bmh.biBitCount = static_cast<int>(viewer->GetRGBMode()) * 8;
    bmh.biCompression = BI_RGB;
    bmh.biSizeImage = viewer->GetBitmapSize();
    bmh.biXPelsPerMeter = 0;
    bmh.biYPelsPerMeter = 0;
    bmh.biClrUsed = 0;
    bmh.biClrImportant = 0;
    bmi.bmiHeader = bmh;

    auto* pBMI = reinterpret_cast<BITMAPINFO*>(&bmi);

    BOOL b = FALSE;
    if(viewer->GetRGBMode() == BMP_RGB8_PALETTE)
    {
        auto* rgb = reinterpret_cast<RGBQUAD*>(BMPPalette::Instance()->m_rgb8_palette[0].data());
        memcpy(pBMI->bmiColors, rgb, sizeof(BMPPalette::Instance()->m_rgb8_palette));
    }
    b = StretchDIBits(hDC, XDest, YDest, nDestWidth, nDestHeight, XSrc, YSrc, 
                      nSrcWidth, nSrcHeight, viewer->GetBitmap(), pBMI,
                      DIB_RGB_COLORS, SRCCOPY);
    TTASSERT(b);
    return b;
}

#elif defined(__APPLE__) && !TARGET_OS_IPHONE

#include <ApplicationServices/ApplicationServices.h>
#include <CoreFoundation/CoreFoundation.h>

typedef vector<ShareWindow> shared_windows_t;

static void EnumerateWindowList(const void *inputDictionary, void *context)
{
    shared_windows_t& windows = *reinterpret_cast<shared_windows_t*>(context);
    ShareWindow wnd = {};

    CFDictionaryRef entry = static_cast<CFDictionaryRef>(inputDictionary);
    CFNumberRef sharingState; /* SInt32 */
    CFNumberRef windowNumber; /* SInt64 */
    CFNumberRef ownerPID;     /* SInt64 */
    CFStringRef windowTitle;
    CGRect rect;

    Boolean status;
    SInt32 sint32;
    SInt64 sint64;

    status = CFDictionaryGetValueIfPresent(entry, kCGWindowSharingState,
                                           reinterpret_cast<const void**>(&sharingState));
    if (status)
    {
        status = CFNumberGetValue(sharingState, kCFNumberSInt32Type,
                                  &sint32);
        if (status && (sint32 == 0))
            return;
    }
    
    status = CFDictionaryGetValueIfPresent(entry, kCGWindowOwnerPID,
                                           reinterpret_cast<const void**>(&ownerPID));
    if (status)
    {
        status = CFNumberGetValue(ownerPID, kCFNumberSInt64Type,
                                  &sint64); 
        if (status)
            wnd.nPID = sint64;
        else
            return;
    }
    else
        return;

    status = CFDictionaryGetValueIfPresent(entry, kCGWindowNumber,
                                           reinterpret_cast<const void**>(&windowNumber));
    if (status)
    {
        status = CFNumberGetValue(windowNumber, kCFNumberSInt64Type,
                                  &sint64); 
        if (status)
            wnd.nWindowID = sint64;
    }

    status = CFDictionaryGetValueIfPresent(entry, kCGWindowOwnerName,
                                           reinterpret_cast<const void**>(&windowTitle));
    if (status)
    {
        CFIndex length = CFStringGetLength(windowTitle);
        status = CFStringGetCString(windowTitle, wnd.szWindowTitle, TT_STRLEN-1,
                                    kCFStringEncodingUTF8);
    }

    CFDictionaryRef rectDictionary;
    status = CFDictionaryGetValueIfPresent(entry, kCGWindowBounds,
                                           reinterpret_cast<const void**>(&rectDictionary));
    if (status)
    {
        status = CGRectMakeWithDictionaryRepresentation(rectDictionary, &rect);
        if (status)
        {
            wnd.nWindowX = rect.origin.x;
            wnd.nWindowY = rect.origin.y;
            wnd.nWidth = rect.size.width;
            wnd.nHeight = rect.size.height;
        }
    }

    //MYTRACE("String '%s' - %d\n", wnd.szWindowTitle, windows.size());

//     CGRect rect;
//     CGError err = CGSGetScreenRectForWindow(_CGSDefaultConnection(), 
//                                             windows[nIndex], &rect);
//     if (err != 0)
//         return FALSE;

    windows.push_back(wnd);
}

TTBOOL PopulateWindowTitles(shared_windows_t& windows)
{
    CFArrayRef windowList = CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly, 
                                                       kCGNullWindowID);
    if (!windowList) {
        return FALSE;
    }

    CFArrayApplyFunction(windowList, 
                         CFRangeMake(0, CFArrayGetCount(windowList)),
                         &EnumerateWindowList, &windows);
    CFRelease(windowList);
    return TRUE;
}

TEAMTALKDLL_API TTBOOL TT_MacOS_GetWindow(IN INT32 nIndex,
                                          OUT ShareWindow* lpShareWindow)
{
    shared_windows_t windows;

    if(!lpShareWindow)
        return FALSE;
    if(!PopulateWindowTitles(windows))
        return FALSE;
    if(nIndex >= static_cast<INT32>(windows.size()))
        return FALSE;

    *lpShareWindow = windows[nIndex];
    
//     lpShareWindow->nWindowID = windowIDs[nIndex];
//     lpShareWindow->nWidth = (INT32)rect.size.width;
//     lpShareWindow->nHeight = (INT32)rect.size.height;
//     tstrsncpy(lpShareWindow->szWindowTitle, 
//                      data.windowTitles[nIndex].c_str(), TT_STRLEN);

    return TRUE;
}

TEAMTALKDLL_API TTBOOL TT_MacOS_GetWindowFromWindowID(IN INT64 nWindowID,
                                                      OUT ShareWindow* lpShareWindow)
{
    shared_windows_t windows;

    if(!lpShareWindow)
        return FALSE;
    if(!PopulateWindowTitles(windows))
        return FALSE;

    for(size_t i=0;i<windows.size();i++)
    {
        if(windows[i].nWindowID == nWindowID)
        {
            *lpShareWindow = windows[i];
            return TRUE;
        }
    }
    return FALSE;
}

TEAMTALKDLL_API INT32 TT_SendDesktopFromWindowID(IN TTInstance* lpTTInstance,
                                                 IN INT64 nWindowID, 
                                                 IN BitmapFormat nBitmapFormat,
                                                 IN DesktopProtocol nDesktopProtocol)
{
    CGImageRef image_ref = nil;
    CGDataProviderRef provider_ref = nil;
    CFDataRef data_ref = nil;
    int ret = -1, bmp_size = -1;
    DesktopWindow wnd = {};
    CFIndex data_len;
    size_t row_bytes;
    size_t rows;
    const UInt8* data_ptr;
    vector<char> buf;
    vector<char> tmp_bmp_buf;

    image_ref = CGWindowListCreateImage(CGRectNull, kCGWindowListOptionIncludingWindow,
                                        nWindowID, kCGWindowImageBoundsIgnoreFraming);
    if(!image_ref)
        goto cleanup;

    row_bytes = CGImageGetBytesPerRow(image_ref);
    rows = CGImageGetHeight(image_ref);

    provider_ref = CGImageGetDataProvider(image_ref);
    if(!provider_ref)
        goto cleanup;

    data_ref = CGDataProviderCopyData(provider_ref);
    if(!data_ref)
        goto cleanup;

    data_len = CFDataGetLength(data_ref);
    data_ptr = CFDataGetBytePtr(data_ref);
    if(data_len == 0)
        goto cleanup;

    //FIXME: this copy shouldn't be nescessary
    buf.assign(data_ptr, data_ptr+data_len);

    wnd.nProtocol = nDesktopProtocol;
    wnd.nWidth = CGImageGetWidth(image_ref);
    wnd.nHeight = CGImageGetHeight(image_ref);
    wnd.nBytesPerLine = row_bytes;
    wnd.frameBuffer = &buf[0];
    wnd.nFrameBufferSize = row_bytes * wnd.nHeight;

    switch(CGImageGetBitsPerPixel(image_ref))
    {
    case 32 :
        wnd.bmpFormat = BMP_RGB32;
        bmp_size = ConvertBitmap(wnd, nBitmapFormat, buf, tmp_bmp_buf);
        break;
    case 24 :
        wnd.bmpFormat = BMP_RGB24;
        bmp_size = ConvertBitmap(wnd, nBitmapFormat, buf, tmp_bmp_buf);
        break;
    case 16 :
        wnd.bmpFormat = BMP_RGB16_555;
        bmp_size = ConvertBitmap(wnd, nBitmapFormat, buf, tmp_bmp_buf);
        break;
    default :
        goto cleanup;
        break;
    }

    if(bmp_size<=0)
        goto cleanup;

    //switch to converted bitmap format
    wnd.bmpFormat = nBitmapFormat;
    wnd.nBytesPerLine = 0;
    wnd.nFrameBufferSize = bmp_size;

    if(tmp_bmp_buf.size())
    {
        wnd.frameBuffer = &tmp_bmp_buf[0];
        ret = TT_SendDesktopWindow(lpTTInstance, &wnd, BMP_NONE);
    }
    else
    {
        wnd.frameBuffer = &buf[0];
        ret = TT_SendDesktopWindow(lpTTInstance, &wnd, BMP_NONE);
    }

cleanup:

    if(data_ref)
        CFRelease(data_ref);

    if(image_ref)
        CGImageRelease(image_ref);

    return ret;
}

#endif

TEAMTALKDLL_API TTBOOL TT_SendDesktopCursorPosition(IN TTInstance* lpTTInstance,
                                                    IN UINT16 nPosX,
                                                    IN UINT16 nPosY)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    return static_cast<TTBOOL>(clientnode->SendDesktopCursor(nPosX, nPosY));
}

TEAMTALKDLL_API TTBOOL TT_SendDesktopInput(IN TTInstance* lpTTInstance,
                                           IN INT32 nUserID,
                                           IN const DesktopInput* lpDesktopInputs,
                                           IN INT32 nDesktopInputCount)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    if(lpDesktopInputs == nullptr)
        return FALSE;

    std::vector<teamtalk::DesktopInput> inputs;
    for(int m=0;m<TT_DESKTOPINPUT_MAX && m<nDesktopInputCount;m++)
    {
        teamtalk::DesktopInput input;
        Convert(lpDesktopInputs[m], input);
        inputs.push_back(input);
    }
    return static_cast<TTBOOL>(clientnode->SendDesktopInput(nUserID, inputs));
}


TEAMTALKDLL_API DesktopWindow* TT_AcquireUserDesktopWindow(IN TTInstance* lpTTInstance, 
                                                           IN INT32 nUserID)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    auto inst = GetClient(lpTTInstance);
    if (!inst)
        return nullptr;

    clientuser_t const user = clientnode->GetUser(nUserID);
    teamtalk::DesktopWindow wnd;
    if (!user || !user->GetDesktopWindow(wnd))
        return nullptr;

    desktop_viewer_t const viewer = user->GetDesktopSession();
    if (!viewer)
        return nullptr;

    DesktopWindow* lpDesktopWindow = inst->PushDesktopWindow(viewer->GetBitmapSize());
    lpDesktopWindow->nWidth = viewer->GetWidth();
    lpDesktopWindow->nHeight = viewer->GetHeight();
    lpDesktopWindow->bmpFormat = static_cast<BitmapFormat>(viewer->GetRGBMode());
    lpDesktopWindow->nSessionID = viewer->GetSessionID();
    lpDesktopWindow->nBytesPerLine = viewer->GetBytesPerLine();
    lpDesktopWindow->nProtocol = DESKTOPPROTOCOL_ZLIB_1;

// static int x = 0;
// tchar buf[400];
// ACE_OS::sprintf(buf, TTEXT("%d %dx%d.bmp"), x++, lpDesktopWindow->nWidth, lpDesktopWindow->nHeight);
// user->GetDesktopSession()->WriteBitmapToFile(buf);
    bool const b = user->GetDesktopWindow(reinterpret_cast<char*>(lpDesktopWindow->frameBuffer),
                                    lpDesktopWindow->nFrameBufferSize);
    TTASSERT(b);
    return lpDesktopWindow;
}

TEAMTALKDLL_API DesktopWindow* TT_AcquireUserDesktopWindowEx(IN TTInstance* lpTTInstance, 
                                                             IN INT32 nUserID,
                                                             IN BitmapFormat nBitmapFormat)
{
    DesktopWindow* lpDesktopWindow = TT_AcquireUserDesktopWindow(lpTTInstance,
                                                                 nUserID);
    if((lpDesktopWindow == nullptr) || lpDesktopWindow->bmpFormat == nBitmapFormat)
        return lpDesktopWindow;
    //TODO: 2 x copy, inefficient
    const char* in_buf = reinterpret_cast<const char*>(lpDesktopWindow->frameBuffer);
    vector<char> in_bmp(in_buf, in_buf+lpDesktopWindow->nFrameBufferSize);
    vector<char> out_bmp;
    DesktopWindow deskwnd = *lpDesktopWindow;
    deskwnd.frameBuffer = in_bmp.data();
    TT_ReleaseUserDesktopWindow(lpTTInstance, lpDesktopWindow);

    int const size = ConvertBitmap(deskwnd, nBitmapFormat, in_bmp, out_bmp);
    if(size>0)
    {
        auto inst = GetClient(lpTTInstance);
        if (!inst)
            return nullptr;

        DesktopWindow* lpNewWindow = inst->PushDesktopWindow(size);
        lpNewWindow->nWidth = deskwnd.nWidth;
        lpNewWindow->nHeight = deskwnd.nHeight;
        lpNewWindow->bmpFormat = nBitmapFormat;
        lpNewWindow->nSessionID = deskwnd.nSessionID;
        lpNewWindow->nBytesPerLine = deskwnd.nBytesPerLine;
        lpNewWindow->nProtocol = deskwnd.nProtocol;
        if(!out_bmp.empty())
            std::memcpy(lpNewWindow->frameBuffer, out_bmp.data(), size);
        else
            std::memcpy(lpNewWindow->frameBuffer, in_bmp.data(), size);
            
        return lpNewWindow;
    }
    
    return nullptr;
   
}

TEAMTALKDLL_API TTBOOL TT_ReleaseUserDesktopWindow(IN TTInstance* lpTTInstance, 
                                                   IN DesktopWindow* lpDesktopWindow)
{
    auto inst = GetClient(lpTTInstance);
    if (!inst)
        return FALSE;

    return static_cast<TTBOOL>(inst->RemoveDesktopWindow(lpDesktopWindow));
}


#if defined(WIN32) /* Windows HOTKEY */

TEAMTALKDLL_API TTBOOL TT_HotKey_Register(IN TTInstance* lpTTInstance,
                                          IN INT32 nHotKeyID, 
                                          IN const INT32* lpnVKCodes,
                                          IN INT32 nVKCodeCount)
{

    auto inst = GetClient(lpTTInstance);
    if(!inst)
        return FALSE;

    HotKeyHook hotkey;
    hotkey.hotkeyid = nHotKeyID;
    hotkey.active = false;
    for(int i=0;i<nVKCodeCount;i++)
        hotkey.keys.insert(lpnVKCodes[i]);
    hotkey.listener = inst->eventhandler.get();

    if(!HOTKEY->HotKeyExists(inst->eventhandler.get(), nHotKeyID))
        HotkeyUsage(1);
    HOTKEY->RegisterHotKey(hotkey);
    return TRUE;
}

TEAMTALKDLL_API TTBOOL TT_HotKey_Unregister(IN TTInstance* lpTTInstance,
                                            IN INT32 nHotKeyID)
{
    auto inst = GetClient(lpTTInstance);
    if(!inst)
        return FALSE;

    if(HOTKEY->HotKeyExists(inst->eventhandler.get(), nHotKeyID))
    {
        HOTKEY->UnregisterHotKey(inst->eventhandler.get(), nHotKeyID);
        HotkeyUsage(-1);
    }
    return TRUE;
}

TEAMTALKDLL_API INT32 TT_HotKey_IsActive(IN TTInstance* lpTTInstance,
                                         IN INT32 nHotKeyID)
{
    auto inst = GetClient(lpTTInstance);
    if(!inst)
        return -1;
    return HOTKEY->IsHotKeyActive(inst->eventhandler.get(), nHotKeyID);
}

TEAMTALKDLL_API TTBOOL TT_HotKey_InstallTestHook(IN TTInstance* lpTTInstance,
                                                 IN HWND hWnd, UINT32 uMsg)
{
    auto inst = GetClient(lpTTInstance);
    if(!inst)
        return FALSE;

    HotkeyUsage(1);

    inst->eventhandler->SetKeyHWND(hWnd, uMsg);
    HOTKEY->AddKeyTester(inst->eventhandler.get());
    return TRUE;
}

TEAMTALKDLL_API TTBOOL TT_HotKey_RemoveTestHook(IN TTInstance* lpTTInstance)
{
    auto inst = GetClient(lpTTInstance);
    if(!inst)
        return FALSE;

    HotkeyUsage(-1);

    inst->eventhandler->SetKeyHWND(nullptr, 0);
    HOTKEY->RemoveKeyTester(inst->eventhandler.get());
    return TRUE;
}

TEAMTALKDLL_API TTBOOL TT_HotKey_GetKeyString(IN TTInstance*  /*lpTTInstance*/,
                                              IN INT32 nVKCode,
                                              OUT TTCHAR szKeyName[TT_STRLEN])
{
#ifndef MAPVK_VK_TO_VSC
#define MAPVK_VK_TO_VSC 0
#endif

    UINT32 scancode = MapVirtualKey(nVKCode, MAPVK_VK_TO_VSC);
    return static_cast<TTBOOL>(::GetKeyNameText( scancode << 16 , szKeyName, TT_STRLEN)>0);
}

#endif /* WIN32 hotkeys */



TEAMTALKDLL_API INT32 TT_DBG_SIZEOF(IN TTType nType)
{
    switch(nType)
    {
    case __NONE :
        return 0;
    case __AUDIOCODEC :
        return sizeof(AudioCodec);
    case __BANNEDUSER :
        return sizeof(BannedUser);
    case __VIDEOFORMAT :
        return sizeof(VideoFormat);
    case __OPUSCODEC :
        return sizeof(OpusCodec);
    case __CHANNEL :
        return sizeof(Channel);
    case __CLIENTSTATISTICS :
        return sizeof(ClientStatistics);
    case __REMOTEFILE :
        return sizeof(RemoteFile);
    case __FILETRANSFER :
        return sizeof(FileTransfer);
    case __SERVERPROPERTIES :
        return sizeof(ServerProperties);
    case __SERVERSTATISTICS :
        return sizeof(ServerStatistics);
    case __SOUNDDEVICE :
        return sizeof(SoundDevice);
    case __SPEEXCODEC :
        return sizeof(SpeexCodec);
    case __TEXTMESSAGE :
        return sizeof(TextMessage);
    case __WEBMVP8CODEC :
        return sizeof(WebMVP8Codec);
    case __TTMESSAGE :
        return sizeof(TTMessage);
    case __USER :
        return sizeof(User);
    case __USERACCOUNT :
        return sizeof(UserAccount);
    case __USERSTATISTICS :
        return sizeof(UserStatistics);
    case __VIDEOCAPTUREDEVICE :
        return sizeof(VideoCaptureDevice);
    case __VIDEOCODEC :
        return sizeof(VideoCodec);
    case __AUDIOCONFIG :
        return sizeof(AudioConfig);
    case __SPEEXVBRCODEC :
        return sizeof(SpeexVBRCodec);
    case __VIDEOFRAME :
        return sizeof(VideoFrame);
    case __AUDIOBLOCK :
        return sizeof(AudioBlock);
    case __AUDIOFORMAT :
        return sizeof(AudioFormat);
    case __MEDIAFILEINFO :
        return sizeof(MediaFileInfo);
    case __DESKTOPINPUT :
        return sizeof(DesktopInput);
    case __CLIENTERRORMSG :
        return sizeof(ClientErrorMsg);
    case __TTBOOL :
        return sizeof(TTBOOL);
    case __INT32 :
        return sizeof(INT32);
    case __UINT32 :
        return sizeof(UINT32);
    case __MEDIAFILESTATUS :
        return sizeof(MediaFileStatus);
    case __SPEEXDSP :
        return sizeof(SpeexDSP);
    case __STREAMTYPE :
        return sizeof(StreamType);
    case __AUDIOPREPROCESSORTYPE :
        return sizeof(AudioPreprocessorType);
    case __AUDIOPREPROCESSOR :
        return sizeof(AudioPreprocessor);
    case __TTAUDIOPREPROCESSOR :
        return sizeof(TTAudioPreprocessor);
    case __MEDIAFILEPLAYBACK :
        return sizeof(MediaFilePlayback);
    case __CLIENTKEEPALIVE :
        return sizeof(ClientKeepAlive);
    case __AUDIOINPUTPROGRESS :
        return sizeof(AudioInputProgress);
    case __JITTERCONFIG :
        return sizeof(JitterConfig);
    case __WEBRTCAUDIOPREPROCESSOR :
        return sizeof(WebRTCAudioPreprocessor);
    case __ENCRYPTIONCONTEXT:
        return sizeof(EncryptionContext);
    case __SOUNDDEVICEEFFECTS:
        return sizeof(SoundDeviceEffects);
    case __DESKTOPWINDOW:
        return sizeof(DesktopWindow);
    case __ABUSEPREVENTION:
        return sizeof(AbusePrevention);
    }
    return 0;
}

TEAMTALKDLL_API VOID* TT_DBG_GETDATAPTR(IN TTMessage* pMsg)
{
    return &pMsg->nPayloadSize;
}

TEAMTALKDLL_API TTBOOL TT_DBG_SetSoundInputTone(IN TTInstance* lpTTInstance,
                                                IN StreamTypes uStreamTypes,
                                                IN INT32 nFrequency)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    clientnode->SetSoundInputTone(uStreamTypes, nFrequency);
    return TRUE;
}

TEAMTALKDLL_API TTBOOL TT_DBG_WriteAudioFileTone(IN const MediaFileInfo* lpMediaFileInfo,
                                                 IN INT32 nFrequency)
{
    double duration = lpMediaFileInfo->uDurationMSec;
    duration /= 1000;
    double samples = lpMediaFileInfo->audioFmt.nSampleRate * duration;

    int const totalsamples_persec = lpMediaFileInfo->audioFmt.nSampleRate * lpMediaFileInfo->audioFmt.nChannels;
    std::vector<short> buffer(totalsamples_persec);

    media::AudioFormat const fmt(lpMediaFileInfo->audioFmt.nSampleRate, lpMediaFileInfo->audioFmt.nChannels);

    // for now only wave-files are supported
    switch (lpMediaFileInfo->audioFmt.nAudioFmt)
    {
    case AFF_WAVE_FORMAT :
        break;
    case AFF_NONE :
    case AFF_CHANNELCODEC_FORMAT :
    case AFF_MP3_16KBIT_FORMAT :
    case AFF_MP3_32KBIT_FORMAT :
    case AFF_MP3_64KBIT_FORMAT :
    case AFF_MP3_128KBIT_FORMAT :
    case AFF_MP3_256KBIT_FORMAT:
    case AFF_MP3_320KBIT_FORMAT :
        return FALSE;
    }

    WavePCMFile wavefile;
    if (!wavefile.NewFile(lpMediaFileInfo->szFileName, fmt.samplerate, fmt.channels))
        return FALSE;
    
    int sampleindex = 0;
    while(samples > 0)
    {
        int const remain = (samples >= lpMediaFileInfo->audioFmt.nSampleRate)? lpMediaFileInfo->audioFmt.nSampleRate : static_cast<int>(samples);
        media::AudioFrame frm(fmt, buffer.data(), remain);
        sampleindex = GenerateTone(frm, sampleindex, nFrequency);
        samples -= remain;
        if (!wavefile.AppendSamples(frm.input_buffer, frm.input_samples))
            return FALSE;
    }
    
    return TRUE;
}

TEAMTALKDLL_API TTBOOL TT_GetChannelFiles(IN TTInstance* lpTTInstance,
                                          IN INT32 nChannelID, 
                                          IN OUT RemoteFile* lpRemoteFiles,
                                          IN OUT INT32* lpnHowMany)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    if(lpnHowMany != nullptr)
    {
        teamtalk::ChannelProp chan;
        if(!clientnode->GetChannelProp(nChannelID, chan))
            return FALSE;

        if(lpRemoteFiles == nullptr)
        {
            *lpnHowMany = static_cast<INT32>(chan.files.size());
            return TRUE;
        }
        
        size_t const less = static_cast<size_t>(*lpnHowMany) < chan.files.size()? *lpnHowMany : chan.files.size();
        for(size_t i=0;i<less;i++)
        {
            TT_GetChannelFile(lpTTInstance, nChannelID, chan.files[i].fileid, &lpRemoteFiles[i]);
        }
        *lpnHowMany = static_cast<INT32>(less);
        return TRUE;
    }
    return FALSE;
}

TEAMTALKDLL_API TTBOOL TT_GetChannelFile(IN TTInstance* lpTTInstance,
                                         IN INT32 nChannelID, 
                                         IN INT32 nFileID, 
                                         OUT RemoteFile* lpRemoteFile)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    if(lpRemoteFile != nullptr)
    {
        clientchannel_t const chan = clientnode->GetChannel(nChannelID);
        teamtalk::RemoteFile ttremotefile;
        if (chan && chan->GetFile(nFileID, ttremotefile, false))
        {
            Convert(ttremotefile, *lpRemoteFile);
            return TRUE;
        }
    }
    return FALSE;
}

TEAMTALKDLL_API TTBOOL TT_GetFileTransferInfo(IN TTInstance* lpTTInstance,
                                              IN INT32 nTransferID, 
                                              OUT FileTransfer* lpFileTransfer)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    if(lpFileTransfer != nullptr)
    {
        teamtalk::FileTransfer transfer;
        int64_t const transferred = 0;
        if(clientnode->GetTransferInfo(nTransferID, transfer))
        {
            Convert(transfer, *lpFileTransfer);
            return TRUE;
        }
    }
    return FALSE;
}

TEAMTALKDLL_API TTBOOL TT_CancelFileTransfer(IN TTInstance* lpTTInstance,
                                             IN INT32 nTransferID)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    return static_cast<TTBOOL>(clientnode->CancelFileTransfer(nTransferID));
}

TEAMTALKDLL_API INT32 TT_DoSubscribe(IN TTInstance* lpTTInstance,
                                     IN INT32 nUserID, 
                                     IN Subscriptions uSubscriptions)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);
    return clientnode->DoSubscribe(nUserID, uSubscriptions);
}

TEAMTALKDLL_API INT32 TT_DoUnsubscribe(IN TTInstance* lpTTInstance,
                                       IN INT32 nUserID, 
                                       IN Subscriptions uSubscriptions)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);
    return clientnode->DoUnsubscribe(nUserID, uSubscriptions);
}

TEAMTALKDLL_API void TT_GetErrorMessage(IN INT32 nError, OUT TTCHAR szErrorMsg[TT_STRLEN])
{
    tstring const err = teamtalk::GetErrorDescription(nError);
    tstrsncpy(szErrorMsg, err.c_str(), TT_STRLEN);
}

TEAMTALKDLL_API TTBOOL TT_GetMessage(IN TTInstance* lpTTInstance, 
                                     OUT TTMessage* pMsg,
                                     IN const INT32* pnWaitMs)
{
    if (!g_LicenseValid)
    {
        pMsg->nClientEvent = CLIENTEVENT_INTERNAL_ERROR;
        pMsg->nSource = 0;
        pMsg->ttType = __CLIENTERRORMSG;
        tstrsncpy(pMsg->clienterrormsg.szErrorMsg,
                         TTEXT("TeamTalk SDK license has expired"),
                         TT_STRLEN);
        return TRUE;
    }

    auto inst = GetClient(lpTTInstance);
    if(inst && (pMsg != nullptr))
    {
        if((pnWaitMs != nullptr) && *pnWaitMs != -1)
        {
            return inst->eventhandler->GetMessage(*pMsg, std::chrono::milliseconds(*pnWaitMs));
        }

        return inst->eventhandler->GetMessage(*pMsg, std::chrono::milliseconds::max());
    }
    return FALSE;
}

TEAMTALKDLL_API TTBOOL TT_PumpMessage(IN TTInstance* lpTTInstance,
                                      IN ClientEvent nEvent,
                                      IN INT32 nIdentifier)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, FALSE);

    auto inst = GetClient(lpTTInstance);
    if (inst && (inst->eventhandler->IsSuspended() != 0))
        return FALSE;

    switch(nEvent) {
    case CLIENTEVENT_USER_STATECHANGE :
        return static_cast<TTBOOL>(clientnode->StartUserTimer(teamtalk::USER_TIMER_UPDATE_USER,
                                          nIdentifier, nIdentifier,
                                          ACE_Time_Value(), ACE_Time_Value()) >= 0);
    default :
        return 0;
    }
 }

TEAMTALKDLL_API INT32 TT_DoMakeChannel(IN TTInstance* lpTTInstance,
                                       IN const Channel* lpChannel)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);
    if(lpChannel != nullptr)
    {
        teamtalk::ChannelProp prop;
        if(!Convert(*lpChannel, prop))
            return -1;

        return clientnode->DoMakeChannel(prop);
    }
    return -1;
}

TEAMTALKDLL_API INT32 TT_DoUpdateChannel(IN TTInstance* lpTTInstance,
                                         IN const Channel* lpChannel)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);

    if(lpChannel != nullptr)
    {
        teamtalk::ChannelProp prop;
        if(!Convert(*lpChannel, prop))
            return -1;

        return clientnode->DoUpdateChannel(prop);
    }
    return -1;
}

TEAMTALKDLL_API INT32 TT_DoRemoveChannel(IN TTInstance* lpTTInstance,
                                         IN INT32 nChannelID)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);

    return clientnode->DoRemoveChannel(nChannelID);
}


TEAMTALKDLL_API INT32 TT_DoMoveUser(IN TTInstance* lpTTInstance,
                                    IN INT32 nUserID, 
                                    IN INT32 nChannelID)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);
    return clientnode->DoMoveUser(nUserID, nChannelID);
}

TEAMTALKDLL_API INT32 TT_DoUpdateServer(IN TTInstance* lpTTInstance,
                                        IN const ServerProperties* lpServerProperties)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);

    if(lpServerProperties != nullptr)
    {
        teamtalk::ServerInfo serverprop;
        teamtalk::ServerInfo tmp;
        // need to get host information to fill out new TCP/UDP ports
        if (clientnode->GetServerInfo(tmp))
            serverprop.hostaddrs = tmp.hostaddrs;
        Convert(*lpServerProperties, serverprop);
        return clientnode->DoUpdateServer(serverprop);
    }
    return -1;
}

TEAMTALKDLL_API INT32 TT_DoListUserAccounts(IN TTInstance* lpTTInstance,
                                            IN INT32 nIndex,
                                            IN INT32 nCount)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);

    return clientnode->DoListUserAccounts(nIndex, nCount);
}

TEAMTALKDLL_API INT32 TT_DoNewUserAccount(IN TTInstance* lpTTInstance,
                                          IN const UserAccount* lpUserAccount)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);

    if(lpUserAccount == nullptr)
        return -1;

    teamtalk::UserAccount intuser;
    Convert(*lpUserAccount, intuser);

    return clientnode->DoNewUserAccount(intuser);
}

TEAMTALKDLL_API INT32 TT_DoDeleteUserAccount(IN TTInstance* lpTTInstance,
                                             IN const TTCHAR* szUsername)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);
    if(szUsername == nullptr)
        return -1;
    return clientnode->DoDeleteUserAccount(szUsername);
}

TEAMTALKDLL_API INT32 TT_DoBanUser(IN TTInstance* lpTTInstance,
                                   IN INT32 nUserID,
                                   IN INT32 nChannelID)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);

    teamtalk::BannedUser ban;
    ban.bantype = teamtalk::BANTYPE_DEFAULT;
    if(nChannelID != 0)
        ban.bantype |= BANTYPE_CHANNEL;

    return clientnode->DoBanUser(nUserID, ban);
}

TEAMTALKDLL_API INT32 TT_DoBanUserEx(IN TTInstance* lpTTInstance,
                                     IN INT32 nUserID,
                                     IN BanTypes uBanTypes)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);
    teamtalk::BannedUser ban;
    ban.bantype = static_cast<teamtalk::BanTypes>(uBanTypes);

    return clientnode->DoBanUser(nUserID, ban);
}

TEAMTALKDLL_API INT32 TT_DoBan(IN TTInstance* lpTTInstance,
                               IN const BannedUser* lpBannedUser)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);
    teamtalk::BannedUser ban;
    if(lpBannedUser != nullptr)
    {
        Convert(*lpBannedUser, ban);
        return clientnode->DoBanUser(0, ban);
    }
    return -1;
}

TEAMTALKDLL_API INT32 TT_DoBanIPAddress(IN TTInstance* lpTTInstance,
                                        IN const TTCHAR* szIPAddress,
                                        IN INT32  /*nChannelID*/)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);

    if(szIPAddress == nullptr)
        return -1;

    teamtalk::BannedUser ban;
    ban.bantype = teamtalk::BANTYPE_DEFAULT;
    ban.ipaddr = szIPAddress;

    return clientnode->DoBanUser(0, ban);
}

TEAMTALKDLL_API INT32 TT_DoUnBanUser(IN TTInstance* lpTTInstance,
                                     IN const TTCHAR* szIPAddress,
                                     IN INT32  /*nChannelID*/)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);
    teamtalk::BannedUser ban;
    ban.bantype = teamtalk::BANTYPE_DEFAULT;
    ban.ipaddr = szIPAddress;
    return clientnode->DoUnBanUser(ban);
}

TEAMTALKDLL_API INT32 TT_DoUnBanUserEx(IN TTInstance* lpTTInstance,
                                       IN const BannedUser* lpBannedUser)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);
    teamtalk::BannedUser ban;
    if(lpBannedUser != nullptr)
    {
        Convert(*lpBannedUser, ban);
        return clientnode->DoUnBanUser(ban);
    }
    return -1;
}

TEAMTALKDLL_API INT32 TT_DoListBans(IN TTInstance* lpTTInstance,
                                    IN INT32 nChannelID,
                                    IN INT32 nIndex, IN INT32 nCount)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);
    return clientnode->DoListBans(nChannelID, nIndex, nCount);
}

TEAMTALKDLL_API INT32 TT_DoSaveConfig(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);
    return clientnode->DoSaveConfig();
}

TEAMTALKDLL_API INT32 TT_DoQueryServerStats(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);
    return clientnode->DoQueryServerStats();
}

TEAMTALKDLL_API INT32 TT_DoQuit(IN TTInstance* lpTTInstance)
{
    clientnode_t clientnode;
    GET_CLIENTNODE_RET(clientnode, lpTTInstance, -1);
    return clientnode->DoQuit();
}

TEAMTALKDLL_API INT32 TT_DesktopInput_KeyTranslate(TTKeyTranslate nTranslate,
                                                   IN const DesktopInput* lpDesktopInputs,
                                                   OUT DesktopInput* lpTranslatedDesktopInputs,
                                                   IN INT32 nDesktopInputCount)
{
    int count = 0;
    for(int i=0;i<nDesktopInputCount;i++)
        TranslateDesktopInput(nTranslate, lpDesktopInputs[i],
                              lpTranslatedDesktopInputs[i])? count++ : count = count;
    return count;
}

TEAMTALKDLL_API INT32 TT_DesktopInput_Execute(IN const DesktopInput* lpDesktopInputs,
                                              IN INT32 nDesktopInputCount)
{
#if defined(WIN32)
    std::vector<INPUT> inputs;

    for(int i=0;i<nDesktopInputCount;i++)
    {
        INPUT input = {};

        if(lpDesktopInputs[i].uMousePosX != TT_DESKTOPINPUT_MOUSEPOS_IGNORE &&
           lpDesktopInputs[i].uMousePosY != TT_DESKTOPINPUT_MOUSEPOS_IGNORE)
        {
            input.type = INPUT_MOUSE;
            input.mi.dwExtraInfo = GetMessageExtraInfo();
            input.mi.dwFlags = MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_MOVE;

            int screen_x = GetSystemMetrics(SM_CXSCREEN);
            int screen_y = GetSystemMetrics(SM_CYSCREEN);
            input.mi.dx = (0xFFFF * lpDesktopInputs[i].uMousePosX) / screen_x;
            input.mi.dy = (0xFFFF * lpDesktopInputs[i].uMousePosY) / screen_y;

            switch(lpDesktopInputs[i].uKeyCode)
            {
            case TT_DESKTOPINPUT_KEYCODE_LMOUSEBTN :
                if((lpDesktopInputs[i].uKeyState & DESKTOPKEYSTATE_DOWN) != 0u)
                    input.mi.dwFlags |= MOUSEEVENTF_LEFTDOWN;
                if((lpDesktopInputs[i].uKeyState & DESKTOPKEYSTATE_UP) != 0u)
                    input.mi.dwFlags |= MOUSEEVENTF_LEFTUP;
                break;
            case TT_DESKTOPINPUT_KEYCODE_MMOUSEBTN :
                if((lpDesktopInputs[i].uKeyState & DESKTOPKEYSTATE_DOWN) != 0u)
                    input.mi.dwFlags |= MOUSEEVENTF_MIDDLEDOWN;
                if((lpDesktopInputs[i].uKeyState & DESKTOPKEYSTATE_UP) != 0u)
                    input.mi.dwFlags |= MOUSEEVENTF_MIDDLEUP;
                break;
            case TT_DESKTOPINPUT_KEYCODE_RMOUSEBTN :
                if((lpDesktopInputs[i].uKeyState & DESKTOPKEYSTATE_DOWN) != 0u)
                    input.mi.dwFlags |= MOUSEEVENTF_RIGHTDOWN;
                if((lpDesktopInputs[i].uKeyState & DESKTOPKEYSTATE_UP) != 0u)
                    input.mi.dwFlags |= MOUSEEVENTF_RIGHTUP;
                break;
            default : break;
            }
            inputs.push_back(input);
        }
        else if(lpDesktopInputs[i].uKeyCode != TT_DESKTOPINPUT_KEYCODE_IGNORE &&
                lpDesktopInputs[i].uKeyState != DESKTOPKEYSTATE_NONE)
        {

            input.type = INPUT_KEYBOARD;
            input.ki.dwExtraInfo = GetMessageExtraInfo();
            //input.ki.wVk = lpDesktopInputs[i].uKeyCode;
            input.ki.wScan = lpDesktopInputs[i].uKeyCode;
            input.ki.dwFlags = KEYEVENTF_SCANCODE;
            if ((lpDesktopInputs[i].uKeyCode & 0x100) != 0u)
                input.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;

            if(lpDesktopInputs[i].uKeyState == DESKTOPKEYSTATE_UP)
                input.ki.dwFlags |= KEYEVENTF_KEYUP;

            inputs.push_back(input);
        }
    }
    if (!inputs.empty())
        return static_cast<INT32>(SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(inputs[0])) != 0);
    return 0;

#elif defined(__APPLE__) && !TARGET_OS_IPHONE

    for(int i=0;i<nDesktopInputCount;i++)
    {
        if(lpDesktopInputs[i].uMousePosX != TT_DESKTOPINPUT_MOUSEPOS_IGNORE &&
           lpDesktopInputs[i].uMousePosY != TT_DESKTOPINPUT_MOUSEPOS_IGNORE)
        {
            CGEventRef event1;
            CGEventType event_type = kCGEventMouseMoved;

            switch(lpDesktopInputs[i].uKeyCode)
            {
            case TT_DESKTOPINPUT_KEYCODE_LMOUSEBTN :
                if(lpDesktopInputs[i].uKeyState == DESKTOPKEYSTATE_UP)
                    event_type = kCGEventLeftMouseUp;
                else if(lpDesktopInputs[i].uKeyState == DESKTOPKEYSTATE_DOWN)
                    event_type = kCGEventLeftMouseDown;
                break;
            case TT_DESKTOPINPUT_KEYCODE_MMOUSEBTN :
//                 if(lpDesktopInputs[i].uKeyState == DESKTOPKEYSTATE_UP)
//                     event_type = kCGEventLeftMouseUp;
//                 else if(lpDesktopInputs[i].uKeyState == DESKTOPKEYSTATE_DOWN)
//                     event_type = kCGEventLeftMouseDown;
                break;
            case TT_DESKTOPINPUT_KEYCODE_RMOUSEBTN :
                if(lpDesktopInputs[i].uKeyState == DESKTOPKEYSTATE_UP)
                    event_type = kCGEventRightMouseUp;
                else if(lpDesktopInputs[i].uKeyState == DESKTOPKEYSTATE_DOWN)
                    event_type = kCGEventRightMouseDown;
                break;
            }
            
            event1 = CGEventCreateMouseEvent(NULL, event_type,
                                             CGPointMake(lpDesktopInputs[i].uMousePosX,
                                                         lpDesktopInputs[i].uMousePosY),
                                             kCGMouseButtonLeft);
            if(event1)
            {
                CGEventPost(kCGSessionEventTap, event1);
                CFRelease(event1);
            }
        }
        else if(lpDesktopInputs[i].uKeyCode != TT_DESKTOPINPUT_KEYCODE_IGNORE &&
                lpDesktopInputs[i].uKeyState != DESKTOPKEYSTATE_NONE)
        {
            CGEventRef event1;
            event1 = CGEventCreateKeyboardEvent(NULL, lpDesktopInputs[i].uKeyCode, 
                                                lpDesktopInputs[i].uKeyState == DESKTOPKEYSTATE_DOWN);
            if(event1)
            {
                CGEventPost(kCGSessionEventTap, event1);
                CFRelease(event1);
            }
        }
    }
#else
    //TODO: Linux, key translate
    (void)lpDesktopInputs;
    (void)nDesktopInputCount;
#endif
    return 0;
}

#if defined(WIN32)

TEAMTALKDLL_API INT32 TT_Mixer_GetMixerCount(void)
{
    return MixerGetCount();
}

TEAMTALKDLL_API TTBOOL TT_Mixer_GetMixerName(IN INT32 nMixerIndex, OUT TTCHAR szMixerName[TT_STRLEN])
{
    if(szMixerName != nullptr)
    {
        MixerGetName(nMixerIndex, szMixerName);
        return TRUE;
    }
    return FALSE;
}

TEAMTALKDLL_API TTBOOL TT_Mixer_GetWaveInName(IN INT32 nWaveDeviceID,
                                              OUT TTCHAR szMixerName[TT_STRLEN])
{
    return static_cast<TTBOOL>(MixerGetWaveInName(nWaveDeviceID, szMixerName));
}

TEAMTALKDLL_API TTBOOL TT_Mixer_GetWaveOutName(IN INT32 nWaveDeviceID,
                                               OUT TTCHAR szMixerName[TT_STRLEN])
{
    return static_cast<TTBOOL>(MixerGetWaveOutName(nWaveDeviceID, szMixerName));
}

TEAMTALKDLL_API TTBOOL TT_Mixer_SetWaveOutMute(IN INT32 nWaveDeviceID, IN MixerControl nControl, TTBOOL bMute)
{
    BOOL result = FALSE;
    InOutValue val = {};
    val.value = bMute;
    switch(nControl)
    {
    case WAVEOUT_MASTER :
        result = static_cast<BOOL>(MixerWaveOut(nWaveDeviceID, MIXER_WAVEOUT_MASTER | MIXER_WAVEOUT_SET | MIXER_WAVEOUT_MUTE, val));
        break;
    case WAVEOUT_WAVE :
        result = static_cast<BOOL>(MixerWaveOut(nWaveDeviceID, MIXER_WAVEOUT_WAVE | MIXER_WAVEOUT_SET | MIXER_WAVEOUT_MUTE, val));
        break;
    case WAVEOUT_MICROPHONE :
        result = static_cast<BOOL>(MixerWaveOut(nWaveDeviceID, MIXER_WAVEOUT_MICROPHONE | MIXER_WAVEOUT_SET | MIXER_WAVEOUT_MUTE, val));
        break;
    }
    return result;
}

TEAMTALKDLL_API INT32 TT_Mixer_GetWaveOutMute(IN INT32 nWaveDeviceID, IN MixerControl nControl)
{
    BOOL result = FALSE;
    InOutValue val = {};
    switch(nControl)
    {
    case WAVEOUT_MASTER :
        result = static_cast<BOOL>(MixerWaveOut(nWaveDeviceID, MIXER_WAVEOUT_MASTER | MIXER_WAVEOUT_GET | MIXER_WAVEOUT_MUTE, val));
        break;
    case WAVEOUT_WAVE :
        result = static_cast<BOOL>(MixerWaveOut(nWaveDeviceID, MIXER_WAVEOUT_WAVE | MIXER_WAVEOUT_GET | MIXER_WAVEOUT_MUTE, val));
        break;
    case WAVEOUT_MICROPHONE :
        result = static_cast<BOOL>(MixerWaveOut(nWaveDeviceID, MIXER_WAVEOUT_MICROPHONE | MIXER_WAVEOUT_GET | MIXER_WAVEOUT_MUTE, val));
        break;
    }
    if(result == 0)
        return -1;

    return val.value;
}

TEAMTALKDLL_API TTBOOL TT_Mixer_SetWaveOutVolume(IN INT32 nWaveDeviceID, IN MixerControl nControl, IN INT32 nVolume)
{
    BOOL result = FALSE;
    InOutValue val = {};
    val.value = nVolume;
    switch(nControl)
    {
    case WAVEOUT_MASTER :
        result = static_cast<BOOL>(MixerWaveOut(nWaveDeviceID, MIXER_WAVEOUT_MASTER | MIXER_WAVEOUT_SET | MIXER_WAVEOUT_VOLUME, val));
        break;
    case WAVEOUT_WAVE :
        result = static_cast<BOOL>(MixerWaveOut(nWaveDeviceID, MIXER_WAVEOUT_WAVE | MIXER_WAVEOUT_SET | MIXER_WAVEOUT_VOLUME, val));
        break;
    case WAVEOUT_MICROPHONE :
        result = static_cast<BOOL>(MixerWaveOut(nWaveDeviceID, MIXER_WAVEOUT_MICROPHONE | MIXER_WAVEOUT_SET | MIXER_WAVEOUT_VOLUME, val));
        break;
    }
    return result;
}

TEAMTALKDLL_API INT32 TT_Mixer_GetWaveOutVolume(IN INT32 nWaveDeviceID, IN MixerControl nControl)
{
    BOOL result = FALSE;
    InOutValue val = {};
    switch(nControl)
    {
    case WAVEOUT_MASTER :
        result = static_cast<BOOL>(MixerWaveOut(nWaveDeviceID, MIXER_WAVEOUT_MASTER | MIXER_WAVEOUT_GET | MIXER_WAVEOUT_VOLUME, val));
        break;
    case WAVEOUT_WAVE :
        result = static_cast<BOOL>(MixerWaveOut(nWaveDeviceID, MIXER_WAVEOUT_WAVE | MIXER_WAVEOUT_GET | MIXER_WAVEOUT_VOLUME, val));
        break;
    case WAVEOUT_MICROPHONE :
        result = static_cast<BOOL>(MixerWaveOut(nWaveDeviceID, MIXER_WAVEOUT_MICROPHONE | MIXER_WAVEOUT_GET | MIXER_WAVEOUT_VOLUME, val));
        break;
    }
    if(result == 0)
        return -1;
    return val.value;
}

TEAMTALKDLL_API TTBOOL TT_Mixer_SetWaveInSelected(IN INT32 nWaveDeviceID, IN MixerControl nControl)
{
    BOOL result = FALSE;
    InOutValue val = {};
    val.value = 1;
    switch(nControl)
    {
    case WAVEIN_WAVEOUT :
        result = static_cast<BOOL>(MixerWaveIn(nWaveDeviceID, MIXER_WAVEIN_WAVEOUT | MIXER_WAVEIN_SET | MIXER_WAVEIN_SELECTED, val));
        break;
    case WAVEIN_LINEIN :
        result = static_cast<BOOL>(MixerWaveIn(nWaveDeviceID, MIXER_WAVEIN_LINEIN | MIXER_WAVEIN_SET | MIXER_WAVEIN_SELECTED, val));
        break;
    case WAVEIN_MICROPHONE :
        result = static_cast<BOOL>(MixerWaveIn(nWaveDeviceID, MIXER_WAVEIN_MICROPHONE | MIXER_WAVEIN_SET | MIXER_WAVEIN_SELECTED, val));
        break;
    }
    return result;
}

TEAMTALKDLL_API INT32 TT_Mixer_GetWaveInSelected(IN INT32 nWaveDeviceID, IN MixerControl nControl)
{
    BOOL result = FALSE;
    InOutValue val = {};
    switch(nControl)
    {
    case WAVEIN_WAVEOUT :
        result = static_cast<BOOL>(MixerWaveIn(nWaveDeviceID, MIXER_WAVEIN_WAVEOUT | MIXER_WAVEIN_GET | MIXER_WAVEIN_SELECTED, val));
        break;
    case WAVEIN_LINEIN :
        result = static_cast<BOOL>(MixerWaveIn(nWaveDeviceID, MIXER_WAVEIN_LINEIN | MIXER_WAVEIN_GET | MIXER_WAVEIN_SELECTED, val));
        break;
    case WAVEIN_MICROPHONE :
        result = static_cast<BOOL>(MixerWaveIn(nWaveDeviceID, MIXER_WAVEIN_MICROPHONE | MIXER_WAVEIN_GET | MIXER_WAVEIN_SELECTED, val));
        break;
    }
    if(result == 0)
        return -1;
    return val.value;
}

TEAMTALKDLL_API TTBOOL TT_Mixer_SetWaveInVolume(IN INT32 nWaveDeviceID, IN MixerControl nControl, IN INT32 nVolume)
{
    BOOL result = FALSE;
    InOutValue val = {};
    val.value = nVolume;
    switch(nControl)
    {
    case WAVEIN_WAVEOUT :
        result = static_cast<BOOL>(MixerWaveIn(nWaveDeviceID, MIXER_WAVEIN_WAVEOUT | MIXER_WAVEIN_SET | MIXER_WAVEIN_VOLUME, val));
        break;
    case WAVEIN_LINEIN :
        result = static_cast<BOOL>(MixerWaveIn(nWaveDeviceID, MIXER_WAVEIN_LINEIN | MIXER_WAVEIN_SET | MIXER_WAVEIN_VOLUME, val));
        break;
    case WAVEIN_MICROPHONE :
        result = static_cast<BOOL>(MixerWaveIn(nWaveDeviceID, MIXER_WAVEIN_MICROPHONE | MIXER_WAVEIN_SET | MIXER_WAVEIN_VOLUME, val));
        break;
    }
    return result;
}

TEAMTALKDLL_API INT32 TT_Mixer_GetWaveInVolume(IN INT32 nWaveDeviceID, IN MixerControl nControl)
{
    BOOL result = FALSE;
    InOutValue val = {};
    switch(nControl)
    {
    case WAVEIN_WAVEOUT :
        result = static_cast<BOOL>(MixerWaveIn(nWaveDeviceID, MIXER_WAVEIN_WAVEOUT | MIXER_WAVEIN_GET | MIXER_WAVEIN_VOLUME, val));
        break;
    case WAVEIN_LINEIN :
        result = static_cast<BOOL>(MixerWaveIn(nWaveDeviceID, MIXER_WAVEIN_LINEIN | MIXER_WAVEIN_GET | MIXER_WAVEIN_VOLUME, val));
        break;
    case WAVEIN_MICROPHONE :
        result = static_cast<BOOL>(MixerWaveIn(nWaveDeviceID, MIXER_WAVEIN_MICROPHONE | MIXER_WAVEIN_GET | MIXER_WAVEIN_VOLUME, val));
        break;
    }
    if(result == 0)
        return -1;
    return val.value;
}

TEAMTALKDLL_API TTBOOL TT_Mixer_SetWaveInBoost(IN INT32 nWaveDeviceID, IN TTBOOL bEnable)
{
    BOOL result = FALSE;
    InOutValue val = {};
    val.value = bEnable;
    result = static_cast<BOOL>(MixerWaveIn(nWaveDeviceID, MIXER_WAVEIN_MICROPHONE | MIXER_WAVEIN_SET | MIXER_WAVEIN_BOOST, val));
    return result;
}

TEAMTALKDLL_API INT32 TT_Mixer_GetWaveInBoost(IN INT32 nWaveDeviceID)
{
    BOOL result = FALSE;
    InOutValue val = {};
    result = static_cast<BOOL>(MixerWaveIn(nWaveDeviceID, MIXER_WAVEIN_MICROPHONE | MIXER_WAVEIN_GET | MIXER_WAVEIN_BOOST, val));
    if(result == 0)
        return -1;
    return val.value;
}

TEAMTALKDLL_API TTBOOL TT_Mixer_SetWaveInMute(IN INT32 nWaveDeviceID, IN TTBOOL bEnable)
{
    BOOL result = FALSE;
    InOutValue val = {};
    val.value = bEnable;
    result = static_cast<BOOL>(MixerWaveIn(nWaveDeviceID, MIXER_WAVEIN_MICROPHONE | MIXER_WAVEIN_SET | MIXER_WAVEIN_MUTE, val));
    return result;
}

TEAMTALKDLL_API INT32 TT_Mixer_GetWaveInMute(IN INT32 nWaveDeviceID)
{
    BOOL result = FALSE;
    InOutValue val = {};
    result = static_cast<BOOL>(MixerWaveIn(nWaveDeviceID, MIXER_WAVEIN_MICROPHONE | MIXER_WAVEIN_GET | MIXER_WAVEIN_MUTE, val));
    if(result == 0)
        return -1;
    return val.value;
}

TEAMTALKDLL_API INT32 TT_Mixer_GetWaveInControlCount(IN INT32 nWaveDeviceID)
{
    BOOL result = FALSE;
    InOutValue val = {};
    result = static_cast<BOOL>(MixerWaveIn(nWaveDeviceID, MIXER_WAVEIN_GETCOUNT, val));
    if(result == 0)
        return -1;
    return val.value;
}

TEAMTALKDLL_API TTBOOL TT_Mixer_GetWaveInControlName(IN INT32 nWaveDeviceID, IN INT32 nControlIndex, OUT TTCHAR szDeviceName[TT_STRLEN])
{
    BOOL result = FALSE;
    InOutValue val = {};
    val.value = nControlIndex;
    result = static_cast<BOOL>(MixerWaveIn(nWaveDeviceID, MIXER_WAVEIN_BYINDEX | MIXER_WAVEIN_GET | MIXER_WAVEIN_NAME, val));
    tstrsncpy(szDeviceName, val.name.data(), TT_STRLEN);
    return result;
}

TEAMTALKDLL_API TTBOOL TT_Mixer_SetWaveInControlSelected(IN INT32 nWaveDeviceID, IN INT32 nControlIndex)
{
    BOOL result = FALSE;
    InOutValue val = {};
    val.value = nControlIndex;
    result = static_cast<BOOL>(MixerWaveIn(nWaveDeviceID, MIXER_WAVEIN_BYINDEX | MIXER_WAVEIN_SET | MIXER_WAVEIN_SELECTED, val));
    return result;
}

TEAMTALKDLL_API TTBOOL TT_Mixer_GetWaveInControlSelected(IN INT32 nWaveDeviceID, IN INT32 nControlIndex)
{
    BOOL result = FALSE;
    InOutValue val = {};
    val.value = nControlIndex;
    result = static_cast<BOOL>(MixerWaveIn(nWaveDeviceID, MIXER_WAVEIN_BYINDEX | MIXER_WAVEIN_GET | MIXER_WAVEIN_SELECTED, val));
    if(result == 0)
        return -1;
    return val.value;
}

TEAMTALKDLL_API TTBOOL TT_Firewall_IsEnabled(void)
{
    return static_cast<TTBOOL>(WinFirewall(false).IsFirewallOn());
}

TEAMTALKDLL_API TTBOOL TT_Firewall_Enable(IN TTBOOL bEnable)
{
    return static_cast<TTBOOL>(WinFirewall(WinFirewall::HasUAE()).EnableFirewall(bEnable != 0));
}

TEAMTALKDLL_API TTBOOL TT_Firewall_AppExceptionExists(IN const TTCHAR* szExecutable)
{
    return static_cast<TTBOOL>(WinFirewall(false).IsApplicationFirewalled(szExecutable));
}

TEAMTALKDLL_API TTBOOL TT_Firewall_AddAppException(IN const TTCHAR* szName, 
                                                   IN const TTCHAR* szExecutable)
{
    if(WinFirewall(WinFirewall::HasUAE()).AddException(szExecutable,
                                                       szName))
        return static_cast<TTBOOL>(WinFirewall(false).IsApplicationFirewalled(szExecutable));
    return FALSE;
}

TEAMTALKDLL_API TTBOOL TT_Firewall_RemoveAppException(IN const TTCHAR* szExecutable)
{
    if(WinFirewall(false).IsApplicationFirewalled(szExecutable))
        return static_cast<TTBOOL>(WinFirewall(WinFirewall::HasUAE()).RemoveException(szExecutable));
    return 0;
}

#endif /* WIN32 */
