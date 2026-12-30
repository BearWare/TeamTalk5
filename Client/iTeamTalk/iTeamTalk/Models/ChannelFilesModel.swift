import SwiftUI
import TeamTalkKit

func copyImportedFile(from source: URL, to destination: URL) throws {
    let scoped = source.startAccessingSecurityScopedResource()
    defer { if scoped { source.stopAccessingSecurityScopedResource() } }

    var coordinationError: NSError?
    var copyError: Error?
    let coordinator = NSFileCoordinator(filePresenter: nil)
    coordinator.coordinate(readingItemAt: source, options: [], error: &coordinationError) { url in
        do {
            let values = try url.resourceValues(forKeys: [.isRegularFileKey, .isSymbolicLinkKey])
            guard values.isRegularFile == true, values.isSymbolicLink != true else {
                throw CocoaError(.fileReadUnknown)
            }
            try FileManager.default.copyItem(at: url, to: destination)
        } catch {
            copyError = error
        }
    }
    if let coordinationError { throw coordinationError }
    if let copyError { throw copyError }
}

final class ChannelFilesModel: ObservableObject {
    struct Transfer: Identifiable {
        private let directory: URL
        let url: URL
        let download: Bool
        var id: URL { url }
        var commandID: Int32?
        var transferID: Int32?
        var progress: Double?
        var finished = false

        init(filename: String, download: Bool) throws {
            let invalid = CharacterSet.controlCharacters.union(CharacterSet(charactersIn: "/\\"))
            guard !filename.isEmpty, filename != ".", filename != "..",
                  filename.rangeOfCharacter(from: invalid) == nil else {
                throw CocoaError(.fileWriteInvalidFileName)
            }
            directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
            url = directory.appendingPathComponent(filename, isDirectory: false)
            guard url.path.utf8.count < TT_STRLEN else {
                throw CocoaError(.fileWriteInvalidFileName)
            }
            self.download = download
            try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: false)
        }

        func removeTemporaryFile() {
            try? FileManager.default.removeItem(at: directory)
        }
    }

    @Published private(set) var files = [TeamTalkRemoteFile]()
    @Published private(set) var transfers = [Transfer]()
    @Published private(set) var channelID: Int32 = 0
    @Published var errorMessage: String?

    private let client = TeamTalkClient.shared
    private var deleteCommands = Set<Int32>()
    private var visible = false
    private var refreshPending = false
    private(set) var session = UUID()

    var canUpload: Bool {
        channelID > 0 && (client.isAdministrator || client.myUserRights & USERRIGHT_UPLOAD_FILES.rawValue != 0)
    }

    var canDownload: Bool {
        client.isAdministrator || client.myUserRights & USERRIGHT_DOWNLOAD_FILES.rawValue != 0
    }

    func canDelete(_ file: TeamTalkRemoteFile) -> Bool {
        if client.isAdministrator || client.isChannelOperator(channelID: file.channelID) { return true }
        guard !file.username.isEmpty else { return false }
        return client.withUser(id: client.myUserID) { TeamTalkString.user(.username, from: $0) == file.username }
    }

    func onAppear() {
        visible = true
        refresh()
    }

    func onDisappear() {
        visible = false
    }

    private func refresh() {
        channelID = client.myChannelID
        files = channelID > 0 ? client.channelFiles(channelID: channelID).sorted {
            $0.name.localizedStandardCompare($1.name) == .orderedAscending
        } : []
    }

    private func scheduleRefresh() {
        guard visible, !refreshPending else { return }
        refreshPending = true
        DispatchQueue.main.async { [weak self] in
            guard let self else { return }
            self.refreshPending = false
            if self.visible { self.refresh() }
        }
    }

    func upload(_ source: URL, session: UUID) {
        guard session == self.session, canUpload, channelID == client.myChannelID else { return }
        do {
            let transfer = try Transfer(filename: source.lastPathComponent, download: false)
            transfers.append(transfer)
            Task { @MainActor [weak self] in
                let result = await Task.detached(priority: .userInitiated) {
                    try copyImportedFile(from: source, to: transfer.url)
                }.result

                guard let self, self.transfers.contains(where: { $0.id == transfer.id }) else {
                    transfer.removeTemporaryFile()
                    return
                }
                guard self.session == session, self.canUpload, self.channelID == self.client.myChannelID else {
                    self.remove(transfer)
                    return
                }
                switch result {
                case .success:
                    self.register(transfer, commandID: self.client.sendFile(channelID: self.channelID, path: transfer.url.path))
                case .failure(let error):
                    self.remove(transfer)
                    self.errorMessage = error.localizedDescription
                }
            }
        } catch {
            errorMessage = error.localizedDescription
        }
    }

    func download(_ file: TeamTalkRemoteFile) {
        guard canDownload, file.channelID == client.myChannelID, files.contains(file) else { return }
        do {
            let transfer = try Transfer(filename: file.name, download: true)
            transfers.append(transfer)
            register(transfer, commandID: client.receiveFile(file, path: transfer.url.path))
        } catch {
            errorMessage = error.localizedDescription
        }
    }

    private func register(_ transfer: Transfer, commandID: Int32) {
        guard commandID > 0 else {
            remove(transfer)
            errorMessage = String(localized: "Failed to start file transfer")
            return
        }
        if let index = transfers.firstIndex(where: { $0.id == transfer.id }) {
            transfers[index].commandID = commandID
        }
    }

    func delete(_ file: TeamTalkRemoteFile) {
        guard file.channelID == client.myChannelID, files.contains(file), canDelete(file) else { return }
        let commandID = client.deleteFile(file)
        if commandID > 0 {
            deleteCommands.insert(commandID)
        } else {
            errorMessage = String(localized: "Failed to delete file")
        }
    }

    func cancel(_ transfer: Transfer) {
        guard let current = transfers.first(where: { $0.id == transfer.id }) else { return }
        if let id = current.transferID {
            guard client.cancelFileTransfer(id: id) else { return }
        } else if current.commandID != nil && !current.finished {
            return
        }
        remove(current)
    }

    private func remove(_ transfer: Transfer) {
        transfers.removeAll { $0.id == transfer.id }
        transfer.removeTemporaryFile()
    }

    func refreshProgress() {
        for index in transfers.indices {
            guard let id = transfers[index].transferID, let info = client.fileTransferInfo(id: id),
                  info.nFileSize > 0 else { continue }
            transfers[index].progress = min(1, max(0, Double(info.nTransferred) / Double(info.nFileSize)))
        }
    }

    private func transferChanged(_ info: FileTransfer) {
        let path = TeamTalkString.localFilePath(info)
        guard let index = transfers.firstIndex(where: { $0.url.path == path }) else { return }
        let transfer = transfers[index]
        switch info.nStatus {
        case FILETRANSFER_ACTIVE:
            transfers[index].commandID = nil
            transfers[index].transferID = info.nTransferID
        case FILETRANSFER_FINISHED:
            if transfer.download {
                transfers[index].transferID = nil
                transfers[index].finished = true
            } else {
                remove(transfer)
            }
        case FILETRANSFER_ERROR, FILETRANSFER_CLOSED:
            remove(transfer)
            errorMessage = String(localized: "File transfer failed")
        default:
            break
        }
    }

    func reset(keepDownloads: Bool = false) {
        session = UUID()
        files.removeAll()
        channelID = 0
        deleteCommands.removeAll()
        for transfer in transfers where !keepDownloads || !transfer.finished {
            if let id = transfer.transferID { client.cancelFileTransfer(id: id) }
            remove(transfer)
        }
        errorMessage = nil
    }
}

extension ChannelFilesModel: TeamTalkEvent {
    func handleTTMessage(_ m: TTMessage) {
        switch m.nClientEvent {
        case CLIENTEVENT_CON_LOST:
            reset(keepDownloads: true)
        case CLIENTEVENT_CMD_MYSELF_LOGGEDOUT:
            reset()
        case CLIENTEVENT_CMD_USER_JOINED, CLIENTEVENT_CMD_USER_LEFT:
            if TeamTalkMessagePayload.user(from: m).nUserID == client.myUserID {
                session = UUID()
                scheduleRefresh()
            }
        case CLIENTEVENT_CMD_FILE_NEW, CLIENTEVENT_CMD_FILE_REMOVE, CLIENTEVENT_CMD_CHANNEL_UPDATE:
            scheduleRefresh()
        case CLIENTEVENT_FILETRANSFER:
            transferChanged(TeamTalkMessagePayload.fileTransfer(from: m))
        case CLIENTEVENT_CMD_SUCCESS:
            deleteCommands.remove(m.nSource)
        case CLIENTEVENT_CMD_ERROR:
            if let transfer = transfers.first(where: { $0.commandID == m.nSource }) {
                remove(transfer)
            } else if deleteCommands.remove(m.nSource) == nil {
                return
            }
            errorMessage = TeamTalkString.clientError(TeamTalkMessagePayload.clientError(from: m))
        default:
            break
        }
    }
}
