import Combine
import SwiftUI
import TeamTalkKit
import UniformTypeIdentifiers

struct ChannelFilesView: View {
    @ObservedObject var model: ChannelFilesModel
    @State private var importing = false
    @State private var importSession = UUID()
    @State private var fileToDelete: TeamTalkRemoteFile?
    @State private var search = ""

    private var filteredFiles: [TeamTalkRemoteFile] {
        guard !search.isEmpty else { return model.files }
        return model.files.filter {
            $0.name.localizedCaseInsensitiveContains(search) || $0.username.localizedCaseInsensitiveContains(search)
        }
    }

    var body: some View {
        List {
            if !model.transfers.isEmpty {
                Section {
                    ForEach(model.transfers) { transfer in
                        transferRow(transfer)
                    }
                } header: {
                    Text("File Transfers")
                } footer: {
                    if model.transfers.contains(where: { $0.finished }) {
                        Text("Save downloads to Files before disconnecting.")
                    }
                }
            }

            Section("Channel Files") {
                if model.channelID == 0 {
                    Text("Join a channel to access files.")
                } else if model.files.isEmpty {
                    Text("No files in this channel")
                } else {
                    ForEach(filteredFiles) { file in
                        fileRow(file)
                    }
                }
            }
        }
        .navigationTitle("Files")
        .searchable(text: $search)
        .toolbar {
            ToolbarItem(placement: .primaryAction) {
                Button {
                    importSession = model.session
                    importing = true
                } label: {
                    Label("Upload Files", systemImage: "square.and.arrow.up")
                }
                .disabled(!model.canUpload)
            }
        }
        .fileImporter(isPresented: $importing, allowedContentTypes: [.data], allowsMultipleSelection: true) { result in
            switch result {
            case .success(let urls):
                for url in urls { model.upload(url, session: importSession) }
            case .failure(let error):
                model.errorMessage = error.localizedDescription
            }
        }
        .alert("Delete File", isPresented: Binding(
            get: { fileToDelete != nil },
            set: { if !$0 { fileToDelete = nil } }
        ), presenting: fileToDelete) { file in
            Button("Delete", role: .destructive) { model.delete(file) }
            Button("Cancel", role: .cancel) {}
        } message: { file in
            Text("Delete \"\(file.name)\" from the channel?")
        }
        .alert("Error", isPresented: Binding(
            get: { model.errorMessage != nil },
            set: { if !$0 { model.errorMessage = nil } }
        )) {
            Button("OK", role: .cancel) {}
        } message: {
            Text(model.errorMessage ?? "")
        }
        .onAppear { model.onAppear() }
        .onDisappear { model.onDisappear() }
        .onReceive(Timer.publish(every: 0.5, on: .main, in: .common).autoconnect()) { _ in
            model.refreshProgress()
        }
    }

    private func fileRow(_ file: TeamTalkRemoteFile) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(file.name)
            let size = ByteCountFormatter.string(fromByteCount: file.size, countStyle: .file)
            Text([size, file.username, file.uploadTime].filter { !$0.isEmpty }.joined(separator: " · "))
                .font(.footnote)
                .foregroundStyle(.secondary)
            HStack {
                if model.canDownload {
                    Button("Download") { model.download(file) }
                }
                if model.canDelete(file) {
                    Spacer()
                    Button("Delete", role: .destructive) { fileToDelete = file }
                }
            }
            .buttonStyle(.borderless)
        }
        .accessibilityElement(children: .contain)
    }

    private func transferRow(_ transfer: ChannelFilesModel.Transfer) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(transfer.url.lastPathComponent)
            if transfer.finished {
                ShareLink(item: transfer.url) {
                    Label("Save or Share", systemImage: "square.and.arrow.up")
                }
            } else {
                HStack {
                    ProgressView(value: transfer.progress) {
                        if transfer.download {
                            Text("Downloading")
                        } else {
                            Text("Uploading")
                        }
                    }
                    Spacer()
                    Button("Cancel", role: .cancel) { model.cancel(transfer) }
                        .disabled(transfer.commandID != nil && transfer.transferID == nil)
                }
                .buttonStyle(.borderless)
            }
        }
        .swipeActions {
            if transfer.finished {
                Button("Remove Download", role: .destructive) { model.cancel(transfer) }
            }
        }
    }
}
