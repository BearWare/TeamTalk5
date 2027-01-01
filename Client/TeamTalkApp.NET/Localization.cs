using System.Globalization;
using System.Windows.Forms;

namespace TeamTalkApp.NET
{
    internal static class Localization
    {
        // Translate designer captions before binding user or server data.
        internal static void Apply(Control control)
        {
            if (CultureInfo.CurrentUICulture.TwoLetterISOLanguageName != "vi")
                return;

            if (control is Form || control is Label || control is ButtonBase ||
                control is GroupBox || control is TabPage)
                control.Text = Get(control.Text);

            var menu = control as MenuStrip;
            if (menu != null)
                TranslateMenu(menu.Items);

            var combo = control as ComboBox;
            if (combo != null && combo.DropDownStyle == ComboBoxStyle.DropDownList)
            {
                for (int i = 0; i < combo.Items.Count; ++i)
                {
                    var caption = combo.Items[i] as string;
                    if (caption != null && Get(caption) != caption)
                        combo.Items[i] = Get(caption);
                }
            }

            foreach (Control child in control.Controls)
                Apply(child);
        }

        private static void TranslateMenu(ToolStripItemCollection items)
        {
            foreach (ToolStripItem item in items)
            {
                item.Text = Get(item.Text);
                var subMenu = item as ToolStripDropDownItem;
                if (subMenu != null && subMenu.HasDropDownItems)
                    TranslateMenu(subMenu.DropDownItems);
            }
        }

        internal static string Get(string text)
        {
            if (CultureInfo.CurrentUICulture.TwoLetterISOLanguageName != "vi")
                return text;

            switch (text)
            {
                case " joined channel": return " đã tham gia kênh";
                case " left channel": return " đã rời khỏi kênh";
                case "&Advanced": return "Nâng c&ao";
                case "&Send": return "Gửi (&S)";
                case "16-bit colors": return "Màu 16 bit";
                case "24-bit colors": return "Màu 24 bit";
                case "32-bit colors": return "Màu 32 bit";
                case "8-bit colors": return "Màu 8 bit";
                case "Aborted audio file for ": return "Đã hủy ghi âm cho ";
                case "Aborted media file stream to channel": return "Đã hủy phát tệp phương tiện vào kênh";
                case "Add application to exception list": return "Thêm ứng dụng vào danh sách ngoại lệ";
                case "Admin": return "Quản trị viên";
                case "Administrator": return "Quản trị viên";
                case "Advanced": return "Nâng cao";
                case "All files (*.*)|*.*": return "Tất cả tệp (*.*)|*.*";
                case "Allow &Voice Transmission": return "Cho phép truyền giọng nói (&V)";
                case "Allow Desktop Access": return "Cho phép điều khiển màn hình";
                case "Allow Vi&deo Transmission": return "Cho phép truyền vi&deo";
                case "Audio": return "Âm thanh";
                case "Audio Channels": return "Kênh âm thanh";
                case "Audio Codec": return "Bộ mã hóa âm thanh";
                case "Audio codec limitations": return "Giới hạn bộ mã hóa âm thanh";
                case "Audio Config": return "Cấu hình âm thanh";
                case "Audio file format": return "Định dạng tệp âm thanh";
                case "Audio file storage": return "Lưu trữ tệp âm thanh";
                case "Audio Format:": return "Định dạng âm thanh:";
                case "Audio Packet Loss": return "Mất gói âm thanh";
                case "Auto save server changes": return "Tự động lưu thay đổi của máy chủ";
                case "Auto-Operator Channels": return "Kênh tự động cấp quyền quản trị";
                case "Automatic  Gain Control (AGC)": return "Tự động điều chỉnh độ khuếch đại (AGC)";
                case "Available Channels": return "Các kênh có sẵn";
                case "Bitrate": return "Tốc độ bit";
                case "Bitrate (kbits/sec)": return "Tốc độ bit (kbps)";
                case "Bitrate (kbps)": return "Tốc độ bit (kbps)";
                case "Broadcast message": return "Tin nhắn thông báo";
                case "Broadcast message from ": return "Tin nhắn thông báo từ ";
                case "Broadcast Messages": return "Tin nhắn thông báo";
                case "Broadcast Text Message": return "Tin nhắn thông báo";
                case "Cancel": return "Hủy";
                case "Capture Format": return "Định dạng quay video";
                case "Change Nickname": return "Thay đổi biệt danh";
                case "Change Status Mode": return "Đổi trạng thái";
                case "Channel": return "Kênh";
                case "Channel chat and Server log": return "Trò chuyện trong kênh và nhật ký máy chủ";
                case "Channel Information": return "Thông tin kênh";
                case "Channel Messages": return "Tin nhắn kênh";
                case "Channel Name": return "Tên kênh";
                case "Channel Path": return "Đường dẫn kênh";
                case "ChannelDlg": return "Thông tin kênh";
                case "Channels": return "Kênh";
                case "Clear": return "Xóa hết";
                case "Client": return "Máy khách";
                case "Client Name": return "Tên máy khách";
                case "Close Desktop": return "Đóng màn hình chia sẻ";
                case "Close Video": return "Đóng video";
                case "Codec": return "Bộ mã hóa";
                case "Color mode": return "Chế độ màu";
                case "Command Error": return "Lỗi lệnh";
                case "Complexity": return "Độ phức tạp";
                case "Connect": return "Kết nối";
                case "Connect to specific server": return "Kết nối với máy chủ cụ thể";
                case "Connected to server": return "Đã kết nối với máy chủ";
                case "Connection": return "Kết nối";
                case "Connection dropped": return "Mất kết nối với máy chủ";
                case "Connection lost": return "Mất kết nối";
                case "Create": return "Tạo";
                case "Create Channel": return "Tạo kênh";
                case "Create/Join New Channel": return "Tạo hoặc tham gia kênh mới";
                case "Default": return "Mặc định";
                case "Default User": return "Người dùng bình thường";
                case "Delete Account": return "Xóa tài khoản";
                case "Delete Channel": return "Xóa kênh";
                case "Delete channel: ": return "Xóa kênh: ";
                case "Delete File": return "Xóa tệp";
                case "Desktop": return "Chia sẻ màn hình";
                case "Desktop Access": return "Quyền điều khiển màn hình";
                case "Desktop Sharing": return "Chia sẻ màn hình";
                case "Desktop Sharing Error": return "Lỗi chia sẻ màn hình";
                case "Desktop TX max": return "Tốc độ gửi màn hình tối đa";
                case "DesktopDlg": return "Màn hình chia sẻ";
                case "Disconnect": return "Ngắt kết nối";
                case "Disk Quota": return "Hạn mức dung lượng";
                case "DLL file lame_enc.dll is required for MP3 encoding": return "Cần có tệp lame_enc.dll để mã hóa MP3";
                case "Do you wish to stop receiving desktops from this user?": return "Bạn có muốn ngừng nhận chia sẻ màn hình từ người dùng này không?";
                case "Do you wish to stop receiving video from this user?": return "Bạn có muốn ngừng nhận video từ người dùng này không?";
                case "Download File": return "Tải tệp xuống";
                case "Enable Desktop Sharing": return "Bật chia sẻ màn hình";
                case "Enable duplex mode (required for echo cancellation)": return "Bật chế độ song công (cần để khử tiếng vọng)";
                case "Enable echo cancellation (remove echo from speakers)": return "Bật khử tiếng vọng từ loa";
                case "Encrypted server": return "Máy chủ được mã hóa";
                case "Error in media file stream to channel": return "Lỗi khi phát tệp phương tiện vào kênh";
                case "Error writing audio file for ": return "Lỗi khi ghi tệp âm thanh cho ";
                case "Exit": return "Thoát";
                case "Failed to connect": return "Không thể kết nối";
                case "Failed to create muxed audio file: ": return "Không thể tạo tệp âm thanh chung: ";
                case "Failed to init sound devices": return "Không thể khởi tạo thiết bị âm thanh";
                case "Failed to init sound input device": return "Không thể khởi tạo thiết bị âm thanh đầu vào";
                case "Failed to init sound output device": return "Không thể khởi tạo thiết bị âm thanh đầu ra";
                case "Failed to initialize sound input device": return "Không thể khởi tạo thiết bị âm thanh đầu vào";
                case "Failed to initialize sound output device": return "Không thể khởi tạo thiết bị âm thanh đầu ra";
                case "Failed to initialize video capture device": return "Không thể khởi tạo thiết bị quay video";
                case "Failed to send shared window": return "Không thể truyền cửa sổ được chia sẻ";
                case "Failed to stream media file. Ensure media file can be played in WMP!": return "Không thể phát tệp phương tiện. Hãy kiểm tra xem Windows Media Player có phát được tệp này không.";
                case "Failed to test selected device": return "Không thể thử thiết bị đã chọn";
                case "File ID": return "ID tệp";
                case "File size": return "Dung lượng tệp";
                case "Filename": return "Tên tệp";
                case "Files": return "Các tệp";
                case "FileTransferDlg": return "Truyền tệp";
                case "Finished audio file for ": return "Đã ghi âm xong cho ";
                case "Finished media file stream to channel": return "Đã phát xong tệp phương tiện vào kênh";
                case "Folder for audio files": return "Thư mục chứa tệp âm thanh";
                case "Folder for audio storage doesn't exist": return "Thư mục lưu âm thanh không tồn tại";
                case "Gain Input": return "Khuếch đại đầu vào";
                case "Gain Level": return "Mức khuếch đại";
                case "History": return "Lịch sử";
                case "Hold down the keys which should be used for Push-To-Talk": return "Nhấn giữ các phím bạn muốn dùng để nói";
                case "Hotkey detection": return "Nhận diện phím tắt";
                case "Ignore silence (DTX)": return "Bỏ qua khoảng lặng (DTX)";
                case "Initial channel": return "Kênh ban đầu";
                case "Initial Channel: {5}\r\n": return "Kênh ban đầu: {5}\r\n";
                case "Input devices": return "Thiết bị đầu vào";
                case "InputBox": return "Nhập thông tin";
                case "Intercept Channel Messages": return "Theo dõi tin nhắn kênh";
                case "Intercept Desktop": return "Theo dõi chia sẻ màn hình";
                case "Intercept User Messages": return "Theo dõi tin nhắn người dùng";
                case "Intercept Video": return "Theo dõi luồng video";
                case "Intercept Voice": return "Theo dõi luồng giọng nói";
                case "Internal Error": return "Lỗi nội bộ";
                case "IP-Address": return "Địa chỉ IP";
                case "IP-address": return "Địa chỉ IP";
                case "Join Channel": return "Tham gia kênh";
                case "Join channel": return "Tham gia kênh";
                case "kbps (0=disabled)": return "kbps (0 = tắt)";
                case "KBytes/sec (0=disabled)": return "KB/giây (0 = tắt)";
                case "Key Combination": return "Tổ hợp phím";
                case "Kick": return "Mời ra";
                case "Kick and Ban": return "Mời ra và chặn";
                case "List User Accounts": return "Danh sách tài khoản người dùng";
                case "Local Video": return "Video cục bộ";
                case "Logged on to server successfully": return "Đã đăng nhập vào máy chủ";
                case "Logged out of server": return "Đã đăng xuất khỏi máy chủ";
                case "Login": return "Đăng nhập";
                case "Loopback Test": return "Thử thu và phát";
                case "Master Volume": return "Âm lượng chính";
                case "Max bitrate": return "Tốc độ bit tối đa";
                case "Max bitrate for audio codecs": return "Tốc độ bit tối đa của bộ mã hóa âm thanh";
                case "Max Users": return "Số người dùng tối đa";
                case "Maximum users to transmit is ": return "Số người được truyền tối đa là ";
                case "Me": return "Tôi";
                case "Media File Properties": return "Thông tin tệp phương tiện";
                case "Media File RX/TX": return "Tệp phương tiện nhận/gửi";
                case "Media File TX max": return "Tốc độ gửi tệp phương tiện tối đa";
                case "Media File:": return "Tệp phương tiện:";
                case "Message": return "Tin nhắn";
                case "Message - ": return "Tin nhắn - ";
                case "Message of the day": return "Tin nhắn trong ngày";
                case "Message of the day (for update)": return "Tin nhắn trong ngày (để cập nhật)";
                case "Microphone input": return "Tín hiệu micro";
                case "Mono": return "Đơn âm";
                case "MP3 format (128kbit)": return "Định dạng MP3 (128 kbps)";
                case "MP3 format (256kbit)": return "Định dạng MP3 (256 kbps)";
                case "MP3 format (64kbit)": return "Định dạng MP3 (64 kbps)";
                case "msec": return "ms";
                case "Must be in a channel to start muxed audio recording": return "Hãy tham gia một kênh trước khi ghi âm chung";
                case "Mute": return "Tắt tiếng";
                case "Mute All": return "Tắt tất cả âm thanh";
                case "Mute all": return "Tắt tất cả âm thanh";
                case "New Message": return "Tin nhắn mới";
                case "Nickname": return "Biệt danh";
                case "No audio recording allowed (save to disk not allowed)": return "Không cho phép ghi âm";
                case "No voice activation (only Push-to-Talk allowed)": return "Chỉ cho phép giữ để nói";
                case "Note": return "Ghi chú";
                case "Note: {4}\r\n": return "Ghi chú: {4}\r\n";
                case "OK": return "Đồng ý";
                case "Op/DeOp": return "Cấp/thu hồi quyền quản trị kênh";
                case "Operator controlled transmissions (classroom)": return "Quản trị viên kiểm soát quyền truyền (lớp học)";
                case "Operator password": return "Mật khẩu quản trị viên kênh";
                case "Operator receive only (only operator see and hear users)": return "Chỉ quản trị viên kênh thấy và nghe người dùng";
                case "Optional": return "Tùy chọn";
                case "Output devices": return "Thiết bị đầu ra";
                case "Owner": return "Người sở hữu";
                case "P2P Connection": return "Kết nối ngang hàng";
                case "Password": return "Mật khẩu";
                case "Permanent Channel": return "Kênh vĩnh viễn";
                case "Preferences": return "Tùy chọn";
                case "Public TeamTalk servers": return "Máy chủ TeamTalk công khai";
                case "Push to Talk": return "Giữ để nói";
                case "Quality": return "Chất lượng";
                case "Recording to ": return "Đang ghi vào ";
                case "RX/TX Total: {0:F}/{1:F} Voice: {2:F}/{3:F} Video: {4:F}/{5:F} Desktop: {6:F}/{7:F} Media Files: {8:F}/{9:F} in KBytes": return "Tổng nhận/gửi: {0:F}/{1:F} Giọng nói: {2:F}/{3:F} Video: {4:F}/{5:F} Màn hình: {6:F}/{7:F} Tệp phương tiện: {8:F}/{9:F} (KB)";
                case "Sample Rate": return "Tần số lấy mẫu";
                case "Save Configuration": return "Lưu cấu hình";
                case "Selected Channels": return "Các kênh đã chọn";
                case "Send": return "Gửi";
                case "Send Text Message": return "Gửi tin nhắn";
                case "Separate audio file for each user in channel": return "Mỗi người dùng trong kênh một tệp";
                case "Server": return "Máy chủ";
                case "Server Authentication": return "Xác thực máy chủ";
                case "Server Bandwidth Limitations": return "Giới hạn băng thông của máy chủ";
                case "Server Information": return "Thông tin máy chủ";
                case "Server Name": return "Tên máy chủ";
                case "Server Properties": return "Thông tin máy chủ";
                case "Server Settings": return "Cài đặt máy chủ";
                case "Server Statistics": return "Thống kê máy chủ";
                case "Server Version": return "Phiên bản máy chủ";
                case "ServerPropertiesDlg": return "Thông tin máy chủ";
                case "Share active window": return "Chia sẻ cửa sổ đang hoạt động";
                case "Share desktop cursor": return "Chia sẻ con trỏ màn hình";
                case "Share entire desktop": return "Chia sẻ toàn bộ màn hình";
                case "Share specific window": return "Chia sẻ cửa sổ cụ thể";
                case "Single audio file for all users in channel": return "Một tệp chung cho cả kênh";
                case "Single user transmission (queued)": return "Lần lượt từng người nói";
                case "Size": return "Dung lượng";
                case "Sound": return "Âm thanh";
                case "Sound devices": return "Thiết bị âm thanh";
                case "Sound Input Control": return "Âm thanh đầu vào";
                case "Sound Output Control": return "Âm thanh đầu ra";
                case "Start audio file for ": return "Đã bắt đầu ghi âm cho ";
                case "Started media file stream to channel": return "Đã bắt đầu phát tệp phương tiện vào kênh";
                case "Status Message": return "Thông điệp trạng thái";
                case "Status Mode": return "Trạng thái";
                case "StatusMsg": return "Thông điệp trạng thái";
                case "Stereo": return "Âm thanh nổi";
                case "Stereo Playback": return "Phát âm thanh nổi";
                case "Storage mode": return "Chế độ lưu";
                case "Store Audio to Disk": return "Lưu âm thanh vào ổ đĩa";
                case "Stream Media File to Channel": return "Phát tệp phương tiện vào kênh";
                case "Subscriptions": return "Đăng ký";
                case "TCP port": return "Cổng TCP";
                case "TCP-port": return "Cổng TCP";
                case "Topic": return "Chủ đề";
                case "Total RX/TX": return "Tổng nhận/gửi";
                case "Total TX max": return "Tổng tốc độ gửi tối đa";
                case "Transmission": return "Truyền dữ liệu";
                case "Transmit interval": return "Khoảng thời gian truyền";
                case "UDP port": return "Cổng UDP";
                case "UDP-port": return "Cổng UDP";
                case "Unable to create channel": return "Không thể tạo kênh";
                case "Unable to join channel": return "Không thể tham gia kênh";
                case "Unable to update channel": return "Không thể cập nhật kênh";
                case "Unknown": return "Không xác định";
                case "Update": return "Cập nhật";
                case "Update Channel": return "Cập nhật kênh";
                case "Update interval": return "Khoảng thời gian cập nhật";
                case "Upload File": return "Tải tệp lên";
                case "User account information\r\n": return "Thông tin tài khoản người dùng\r\n";
                case "User Account Properties": return "Thuộc tính tài khoản người dùng";
                case "User Accounts": return "Tài khoản người dùng";
                case "User can ban users from logging in": return "Chặn người dùng đăng nhập";
                case "User can create temporary channels": return "Tạo kênh tạm thời";
                case "User can create/modify channels": return "Tạo và chỉnh sửa kênh";
                case "User can download files": return "Tải tệp xuống";
                case "User can get remote access to desktop sessions": return "Điều khiển màn hình từ xa";
                case "User can kick users off the server": return "Mời người dùng ra khỏi máy chủ";
                case "User can log in multiple times": return "Đăng nhập nhiều lần";
                case "User can make other users channel operator": return "Cấp quyền quản trị kênh cho người khác";
                case "User can move users between channels": return "Di chuyển người dùng giữa các kênh";
                case "User can see users in all channels": return "Xem người dùng trong mọi kênh";
                case "User can transmit audio files (wav, mp3)": return "Phát tệp âm thanh (wav, mp3)";
                case "User can transmit desktop session": return "Chia sẻ màn hình";
                case "User can transmit video data (webcam)": return "Truyền video từ camera";
                case "User can transmit video files (avi, mpg)": return "Phát tệp video (avi, mpg)";
                case "User can transmit voice data (microphone)": return "Truyền giọng nói từ micro";
                case "User can update server properties": return "Cập nhật thông tin máy chủ";
                case "User can upload files": return "Tải tệp lên";
                case "User Data": return "Dữ liệu người dùng";
                case "User ID": return "ID người dùng";
                case "User Information": return "Thông tin người dùng";
                case "User Messages": return "Tin nhắn người dùng";
                case "User Rights": return "Quyền của người dùng";
                case "User Timeout": return "Thời gian chờ của người dùng";
                case "User Type": return "Loại người dùng";
                case "UserData": return "Dữ liệu người dùng";
                case "UserData: {2}\r\n": return "Dữ liệu người dùng: {2}\r\n";
                case "Username": return "Tên người dùng";
                case "Username: {0}\r\n": return "Tên người dùng: {0}\r\n";
                case "UserRights: {3}\r\n": return "Quyền người dùng: {3}\r\n";
                case "Users": return "Người dùng";
                case "Users can broadcast text messages": return "Gửi tin nhắn thông báo";
                case "UserType: {1}\r\n": return "Loại người dùng: {1}\r\n";
                case "VBR Constraint": return "Giới hạn VBR";
                case "Version": return "Phiên bản";
                case "Video Capture": return "Quay video";
                case "Video Capture Device": return "Thiết bị quay video";
                case "Video Capture RX/TX": return "Video nhận/gửi";
                case "Video Capture Tx max": return "Tốc độ gửi video tối đa";
                case "Video Codec": return "Bộ mã hóa video";
                case "Video device hasn't been configured in Preferences": return "Chưa thiết lập thiết bị video trong phần Tùy chọn";
                case "Video Devices": return "Thiết bị video";
                case "Video Format:": return "Định dạng video:";
                case "Video Frame Loss": return "Mất khung hình video";
                case "Video TX": return "Truyền video";
                case "VideoDlg": return "Video";
                case "View Channel Information": return "Xem thông tin kênh";
                case "View User Information": return "Xem thông tin người dùng";
                case "Voice": return "Giọng nói";
                case "Voice Activation": return "Kích hoạt bằng giọng nói";
                case "Voice Activation Level": return "Ngưỡng kích hoạt bằng giọng nói";
                case "Voice RX/TX": return "Giọng nói nhận/gửi";
                case "Voice TX": return "Truyền giọng nói";
                case "Voice TX max": return "Tốc độ gửi giọng nói tối đa";
                case "Wave format": return "Định dạng Wave";
                case "Window to Share": return "Chia sẻ cửa sổ";
                case "{0} [Voice={1}, Video={2}, Desktop={3}, MediaFile={4}]": return "{0} [Giọng nói={1}, Video={2}, Màn hình={3}, Tệp phương tiện={4}]";
                case "{0}/{1} KBytes": return "{0}/{1} KB";
                default: return text;
            }
        }
    }
}
