import Foundation
import TeamTalkC

public struct TeamTalkRemoteFile: Identifiable, Equatable {
    public let id: Int32
    public let channelID: Int32
    public let name: String
    public let size: Int64
    public let username: String
    public let uploadTime: String

    init(_ file: RemoteFile) {
        id = file.nFileID
        channelID = file.nChannelID
        name = TeamTalkString.decode(file.szFileName)
        size = file.nFileSize
        username = TeamTalkString.decode(file.szUsername)
        uploadTime = TeamTalkString.decode(file.szUploadTime)
    }
}

extension TeamTalkClient {
    public func channelFiles(channelID: Int32) -> [TeamTalkRemoteFile] {
        var count: Int32 = 0
        guard TT_GetChannelFiles(instance, channelID, nil, &count) != 0, count > 0 else {
            return []
        }

        var files = [RemoteFile](repeating: RemoteFile(), count: Int(count))
        guard TT_GetChannelFiles(instance, channelID, &files, &count) != 0 else {
            return []
        }
        return files.prefix(Int(count)).map(TeamTalkRemoteFile.init)
    }

    public func sendFile(channelID: Int32, path: String) -> Int32 {
        TT_DoSendFile(instance, channelID, path)
    }

    public func receiveFile(_ file: TeamTalkRemoteFile, path: String) -> Int32 {
        TT_DoRecvFile(instance, file.channelID, file.id, path)
    }

    public func deleteFile(_ file: TeamTalkRemoteFile) -> Int32 {
        TT_DoDeleteFile(instance, file.channelID, file.id)
    }

    public func fileTransferInfo(id: Int32) -> FileTransfer? {
        var transfer = FileTransfer()
        guard TT_GetFileTransferInfo(instance, id, &transfer) != 0 else { return nil }
        return transfer
    }

    @discardableResult
    public func cancelFileTransfer(id: Int32) -> Bool {
        TT_CancelFileTransfer(instance, id) != 0
    }
}

extension TeamTalkMessagePayload {
    public static func fileTransfer(from message: TTMessage) -> FileTransfer {
        message.filetransfer
    }
}

extension TeamTalkString {
    public static func localFilePath(_ transfer: FileTransfer) -> String {
        decode(transfer.szLocalFilePath)
    }
}
