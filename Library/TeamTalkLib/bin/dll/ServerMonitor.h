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

#if !defined(SERVERMONITOR_H)
#define SERVERMONITOR_H

#include "teamtalk/server/ServerNode.h"

#include "TeamTalkSrv.h"

class ServerMonitor : public teamtalk::ServerNodeListener
{
public:
    ServerMonitor();

    void OnUserConnected(const teamtalk::ServerUser& user) override;
    void OnUserLogin(const teamtalk::ServerUser& user) override;
    void OnUserAuthFailed(const teamtalk::ServerUser& user,
                          const tstring& username) override;
    void OnUserLoginBanned(const teamtalk::ServerUser& user) override;
    void OnUserLoggedOut(const teamtalk::ServerUser& user) override;
    void OnUserDisconnected(const teamtalk::ServerUser& user) override;
    void OnUserCryptError(const teamtalk::ServerUser& user, int sslerr,
                          const tstring& msg) override;
    void OnUserDropped(const teamtalk::ServerUser& user) override;

    void OnUserKicked(const teamtalk::ServerUser& kickee,
                      const teamtalk::ServerUser* kicker,
                      const teamtalk::ServerChannel* channel) override;
    void OnUserBanned(const teamtalk::ServerUser& banee,
                      const teamtalk::ServerUser& banner) override;
    void OnUserBanned(const tstring& ipaddr,
                      const teamtalk::ServerUser& banner) override;
    void OnUserBanned(const teamtalk::ServerUser& banner, const teamtalk::BannedUser& ban) override;
    void OnUserUnbanned(const teamtalk::ServerUser& user,
                        const teamtalk::BannedUser& ban) override;
    void OnUserUpdated(const teamtalk::ServerUser& user) override;
    void OnUserSubscribe(const teamtalk::ServerUser& user,
                         const teamtalk::ServerUser& subscriptuser) override;
    void OnUserJoinChannel(const teamtalk::ServerUser& user,
                           const teamtalk::ServerChannel& channel) override;
    void OnUserLeaveChannel(const teamtalk::ServerUser& user,
                            const teamtalk::ServerChannel& channel) override;
    void OnUserMoved(const teamtalk::ServerUser& mover,
                     const teamtalk::ServerUser& movee) override;
    void OnUserMessage(const teamtalk::ServerUser& from,
                       const teamtalk::ServerUser& to,
                       const teamtalk::TextMessage& msg) override;
    void OnChannelMessage(const teamtalk::ServerUser& from,
                          const teamtalk::ServerChannel& channel,
                          const teamtalk::TextMessage& msg) override;
    void OnBroadcastMessage(const teamtalk::ServerUser& from,
                            const teamtalk::TextMessage& msg) override;
    void OnCustomMessage(const teamtalk::ServerUser& from,
                         const teamtalk::ServerUser& to,
                         const teamtalk::TextMessage& msg) override;

    void OnUserUpdateStream(const teamtalk::ServerUser& user,
                            const teamtalk::ServerChannel& channel,
                            teamtalk::StreamType stream, int streamid) override;

    void OnChannelCreated(const teamtalk::ServerChannel& channel,
                          const teamtalk::ServerUser* user = nullptr) override;
    void OnChannelUpdated(const teamtalk::ServerChannel& channel,
                          const teamtalk::ServerUser* user = nullptr) override;
    void OnChannelRemoved(const teamtalk::ServerChannel& channel,
                          const teamtalk::ServerUser* user = nullptr) override;

    void OnFileUploaded(const teamtalk::ServerUser& user,
                        const teamtalk::ServerChannel& chan,
                        const teamtalk::RemoteFile& file) override;
    void OnFileDownloaded(const teamtalk::ServerUser& user,
                          const teamtalk::ServerChannel& chan,
                          const teamtalk::RemoteFile& file) override;
    void OnFileDeleted(const teamtalk::ServerUser& user,
                       const teamtalk::ServerChannel& chan,
                       const teamtalk::RemoteFile& file) override;

    void OnServerUpdated(const teamtalk::ServerUser* user,
                         const teamtalk::ServerSettings& srvprop) override;
    void OnSaveConfiguration(const teamtalk::ServerUser* user = nullptr) override;

    void OnShutdown(const teamtalk::ServerStats& stats) override;

    using userconnected_t = std::map<VOID*, UserConnectedCallback*>;
    userconnected_t m_userconnected;

    using userloggedin_t = std::map<VOID*, UserLoggedInCallback*>;
    userloggedin_t m_userloggedin;

    using userloggedout_t = std::map<VOID*, UserLoggedOutCallback*>;
    userloggedout_t m_userloggedout;

    using userdisconnected_t = std::map<VOID*, UserDisconnectedCallback*>;
    userdisconnected_t m_userdisconnected;

    using usertimedout_t = std::map<VOID*, UserTimedoutCallback*>;
    usertimedout_t m_usertimedout;

    using userkicked_t = std::map<VOID*, UserKickedCallback*>;
    userkicked_t m_userkicked;

    using userbanned_t = std::map<VOID*, UserBannedCallback*>;
    userbanned_t m_userbanned;

    using userunbanned_t = std::map<VOID*, UserUnbannedCallback*>;
    userunbanned_t m_userunbanned;

    using userupdate_t = std::map<VOID*, UserUpdatedCallback*>;
    userupdate_t m_userupdate;

    using userjoinedchannel_t = std::map<VOID*, UserJoinedChannelCallback*>;
    userjoinedchannel_t m_userjoined;

    using userleftchannel_t = std::map<VOID*, UserLeftChannelCallback*>;
    userleftchannel_t m_userleft;

    using usermoved_t = std::map<VOID*, UserMovedCallback*>;
    usermoved_t m_usermoved;

    using usertextmsg_t = std::map<VOID*, UserTextMessageCallback*>;
    usertextmsg_t m_usertextmsg;

    using chancreated_t = std::map<VOID*, ChannelCreatedCallback*>;
    chancreated_t m_chancreated;

    using chanupdated_t = std::map<VOID*, ChannelUpdatedCallback*>;
    chanupdated_t m_chanupdated;

    using chanremoved_t = std::map<VOID*, ChannelRemovedCallback*>;
    chanremoved_t m_chanremoved;

    using fileupload_t = std::map<VOID*, FileUploadedCallback*>;
    fileupload_t m_fileupload;

    using filedownload_t = std::map<VOID*, FileDownloadedCallback*>;
    filedownload_t m_filedownload;

    using filedelete_t = std::map<VOID*, FileDeletedCallback*>;
    filedelete_t m_filedelete;

    using serverupdated_t = std::map<VOID*, ServerUpdatedCallback*>;
    serverupdated_t m_serverupdated;

    using saveservercfg_t = std::map<VOID*, SaveServerConfigCallback*>;
    saveservercfg_t m_saveservercfg;

    teamtalk::ErrorMsg AuthenticateUser(teamtalk::ServerNode* servernode, 
                                        teamtalk::ServerUser& user,
                                        teamtalk::UserAccount& useraccount) override; //user-type is set, therefore not const
    teamtalk::ErrorMsg JoinChannel(const teamtalk::ServerUser& user, const teamtalk::ServerChannel& chan) override;
    teamtalk::ErrorMsg RemoveChannel(const teamtalk::ServerChannel& chan, const teamtalk::ServerUser* user = nullptr) override;
    teamtalk::ErrorMsg GetUserAccount(const teamtalk::ServerUser& user,
                                      teamtalk::UserAccount& useraccount) override;
    teamtalk::ErrorMsg GetRegUsers(const teamtalk::ServerUser& user,
                                   teamtalk::useraccounts_t& users) override;
    teamtalk::ErrorMsg AddRegUser(const teamtalk::ServerUser& user,
                                  const teamtalk::UserAccount& useraccount) override;
    teamtalk::ErrorMsg DeleteRegUser(const teamtalk::ServerUser& user,
                                     const tstring& username) override;

    teamtalk::ErrorMsg AddUserBan(const teamtalk::ServerUser& banner, const teamtalk::ServerUser& banee, teamtalk::BanTypes bantype) override;
    teamtalk::ErrorMsg AddUserBan(const teamtalk::ServerUser& banner, const teamtalk::BannedUser& ban) override;
    teamtalk::ErrorMsg RemoveUserBan(const teamtalk::ServerUser& user, const teamtalk::BannedUser& ban) override;
    teamtalk::ErrorMsg GetUserBans(const teamtalk::ServerUser& user, std::vector<teamtalk::BannedUser>& bans) override;

    teamtalk::ErrorMsg ChangeNickname(const teamtalk::ServerUser& user, const tstring& newnick) override;
    teamtalk::ErrorMsg ChangeStatus(const teamtalk::ServerUser& user, int mode, const tstring& status) override;

    teamtalk::ErrorMsg SaveConfiguration(const teamtalk::ServerUser& user, teamtalk::ServerNode& servernode) override;

    TTSInstance* m_ttInst;

    using login_t = std::map<VOID*, UserLoginCallback*>;
    login_t m_login_callbacks;

    using createuseraccount_t = std::map<VOID*, UserCreateUserAccountCallback*>;
    createuseraccount_t m_createuseraccount_callback;

    using deleteuseraccount_t = std::map<VOID*, UserDeleteUserAccountCallback*>;
    deleteuseraccount_t m_deleteuseraccount_callback;

    using addserverban_t = std::map<VOID*, UserAddServerBanCallback*>;
    addserverban_t m_addserverban_callback;

    using addserverbanip_t = std::map<VOID*, UserAddServerBanIPAddressCallback*>;
    addserverbanip_t m_addserverbanip_callback;

    using deleteserverban_t = std::map<VOID*, UserDeleteServerBanCallback*>;
    deleteserverban_t m_deleteserverban_callback;

    using changenickname_t = std::map<VOID*, UserChangeNicknameCallback*>;
    changenickname_t m_changenickname_callback;

    using changestatus_t = std::map<VOID*, UserChangeStatusCallback*>;
    changestatus_t m_changestatus_callback;

};

#endif /* SERVERMONITOR_H */
