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

using System;
using System.Collections.Generic;
using System.Text;
using System.Drawing;
using System.Diagnostics;
using System.Windows.Forms;
using BearWare;

namespace TeamTalkApp.NET
{
    class UsersView
    {
        TeamTalkBase ttclient;
        ListView listview;

        public UsersView(TeamTalkBase tt, ListView list)
        {
            ttclient = tt;
            listview = list;
            listview.Columns.Add("ID");
            listview.Columns.Add(Localization.Get("Nickname"));
            listview.Columns.Add(Localization.Get("Username"));
            listview.Columns.Add(Localization.Get("Channel"));
            listview.Columns.Add(Localization.Get("IP-Address"));
            listview.Columns.Add(Localization.Get("StatusMsg"));
            listview.Columns.Add(Localization.Get("User Type"));
            listview.Columns.Add(Localization.Get("UserData"));

            ttclient.OnCmdUserLoggedIn += new TeamTalkBase.UserUpdate(ttclient_OnCmdUserLoggedIn);
            ttclient.OnCmdUserLoggedOut += new TeamTalkBase.UserUpdate(ttclient_OnCmdUserLoggedOut);
            ttclient.OnCmdUserUpdate += new TeamTalkBase.UserUpdate(ttclient_OnCmdUserUpdate);
        }

        int GetSelectedUser()
        {
            if (listview.SelectedItems.Count > 0)
                return (int)listview.SelectedItems[0].Tag;
            return 0;
        }

        ListViewItem GetUser(int userid)
        {
            foreach (ListViewItem item in listview.Items)
                if ((int)item.Tag == userid)
                    return item;
            return null;
        }

        public List<int> GetUsers()
        {
            List<int> users = new List<int>();
            foreach (ListViewItem item in listview.Items)
                users.Add((int)item.Tag);
            return users;
        }

        void ttclient_OnCmdUserLoggedIn(User user)
        {
            ListViewItem item = new ListViewItem();
            item.Text = user.nUserID.ToString();
            item.SubItems.Add(user.szNickname);
            item.SubItems.Add(user.szUsername);
            string chanpath = "";
            if (user.nChannelID > 0)
                ttclient.GetChannelPath(user.nChannelID, ref chanpath);
            item.SubItems.Add(chanpath);
            item.SubItems.Add(user.szIPAddress);
            item.SubItems.Add(user.szStatusMsg);
            item.SubItems.Add((user.uUserType & UserType.USERTYPE_ADMIN) == UserType.USERTYPE_ADMIN ? Localization.Get("Admin") : Localization.Get("Default"));
            item.SubItems.Add(user.nUserData.ToString());
            item.Tag = user.nUserID;
            listview.Items.Add(item);
        }

        void ttclient_OnCmdUserLoggedOut(User user)
        {
            listview.Items.Remove(GetUser(user.nUserID));
        }

        void ttclient_OnCmdUserUpdate(User user)
        {
            ListViewItem item = GetUser(user.nUserID);
            if (item == null)
                return;

            item.SubItems[1].Text = user.szNickname;
            string chanpath = "";
            if (user.nChannelID > 0)
                ttclient.GetChannelPath(user.nChannelID, ref chanpath);
            item.SubItems[3].Text = chanpath;
            item.SubItems[4].Text = user.szIPAddress;
            item.SubItems[5].Text = user.szStatusMsg;
        }

    }
}
