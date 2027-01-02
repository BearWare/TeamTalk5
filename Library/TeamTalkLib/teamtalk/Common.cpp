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

#include "Common.h"

#include "Channel.h"
#include "Commands.h"
#include "myace/MyINet.h"
#include "mystd/MyStd.h"

#include <ctime>
#include <limits>
#include <regex>
#include <string>

namespace teamtalk
{

    ServerProperties::ServerProperties() : systemid(SERVER_WELCOME)
    {
    }

    RemoteFile::RemoteFile()
    {
        uploadtime = std::chrono::system_clock::now();
    }

    UserAccount::UserAccount()
    {
        lastupdated = std::chrono::system_clock::now();
    }

    bool UserAccount::IsWebLogin() const
    {
#if defined(ENABLE_TEAMTALKPRO)
        tstring const bwregex = Utf8ToUnicode(WEBLOGIN_BEARWARE_POSTFIX.data()) + tstring(TTEXT("$"));
        return std::regex_search(username.c_str(), BuildRegex(bwregex));
#else
        return false;
#endif
    }

    bool BannedUser::Same(const BannedUser& user) const
    {
        bool same = user.bantype == this->bantype;
        if ((bantype & BANTYPE_IPADDR) != BANTYPE_NONE)
            same &= user.ipaddr == this->ipaddr;
        if ((bantype & BANTYPE_CHANNEL) != BANTYPE_NONE)
            same &= user.chanpath == this->chanpath;
        if ((bantype & BANTYPE_USERNAME) != BANTYPE_NONE)
            same &= user.username == this->username;
        return same;
    }

    bool BannedUser::IsExpired(std::chrono::system_clock::time_point now) const
    {
        if (!HasExpiration())
            return false;
        return now >= banexpire;
    }

    uint32_t BannedUser::GetDurationMSec() const
    {
        if (!HasExpiration() || banexpire <= bantime)
            return 0;
        auto const ms = std::chrono::duration_cast<std::chrono::milliseconds>(banexpire - bantime).count();
        if (ms <= 0)
            return 0;
        if (ms > static_cast<int64_t>((std::numeric_limits<uint32_t>::max)()))
            return (std::numeric_limits<uint32_t>::max)();
        return static_cast<uint32_t>(ms);
    }

    uint32_t BannedUser::GetRemainingMSec(std::chrono::system_clock::time_point now) const
    {
        if (!HasExpiration() || now >= banexpire)
            return 0;
        auto const ms = std::chrono::duration_cast<std::chrono::milliseconds>(banexpire - now).count();
        if (ms <= 0)
            return 1;
        if (ms > static_cast<int64_t>((std::numeric_limits<uint32_t>::max)()))
            return (std::numeric_limits<uint32_t>::max)();
        return static_cast<uint32_t>(ms);
    }

    bool BannedUser::Match(const BannedUser& user) const
    {
        if (IsExpired())
            return false;

        bool match = bantype != BANTYPE_NONE;

        if (((bantype & BANTYPE_IPADDR) != BANTYPE_NONE) && (!ipaddr.empty()))
        {
            const tstring rgxsubnet = TTEXT("^") TTEXT("(.*)/(\\d+)") TTEXT("$");
#if defined(UNICODE)
            std::wsmatch sm;
            std::wstring bannedip = ipaddr;
#else
            std::smatch sm;
            std::string const bannedip = ipaddr.c_str();
#endif
            if (user.ipaddr.empty())
            {
                match = false; // do not report banned if user has no IP-address
            }
            else if (std::regex_search(bannedip, sm, BuildRegex(rgxsubnet)) && sm.size() == 3)
            {
                // check if network ban
                tstring const net = sm[1].str();
                uint32_t const prefix = String2I(sm[2].str());
                // match &= INetAddrNetwork(user.ipaddr, prefix) == net;
                // to prevent invalid network (192.168.1.0/23 = 192.168.0.0/23) ?
                match &= INetAddrNetwork(user.ipaddr, prefix) == INetAddrNetwork(net, prefix);
            }
            else
            {
                tstring const rgx = TTEXT("^") + ipaddr + TTEXT("$");
                match &= std::regex_search(user.ipaddr.c_str(), BuildRegex(rgx));
            }
        }

        if ((bantype & BANTYPE_USERNAME) != BANTYPE_NONE)
            match &= username == user.username;

        if ((bantype & BANTYPE_CHANNEL) != BANTYPE_NONE)
            match &= ChannelsEquals(chanpath, user.chanpath);

        return match;
    }


    std::vector<int> ConvertFrameSizes(const std::vector<uint16_t>& in)
    {
        std::vector<int> out(in.size());
        for(size_t i=0;i<in.size();i++)
            out[i] = in[i];
        return out;
    }

    int SumFrameSizes(const std::vector<uint16_t>& in)
    {
        int result = 0;
        for(unsigned short i : in)
            result += i;
        return result;
    }
    std::vector<uint16_t> ConvertFrameSizes(const std::vector<int>& in)
    {
        std::vector<uint16_t> out(in.size());
        for(size_t i=0;i<in.size();i++)
            out[i] = in[i];
        return out;
    }
    int SumFrameSizes(const std::vector<int>& in)
    {
        int result = 0;
        for(int i : in)
            result += i;
        return result;
    }

    int AFFToMP3Bitrate(AudioFileFormat aff)
    {
        switch(aff)
        {
        case AFF_MP3_16KBIT_FORMAT: return 16000;
        case AFF_MP3_32KBIT_FORMAT: return 32000;
        case AFF_MP3_64KBIT_FORMAT: return 64000;
        case AFF_MP3_128KBIT_FORMAT: return 128000;
        case AFF_MP3_256KBIT_FORMAT: return 256000;
        case AFF_MP3_320KBIT_FORMAT: return 320000;
        default: return 0;
        }
    }
} // namespace teamtalk
