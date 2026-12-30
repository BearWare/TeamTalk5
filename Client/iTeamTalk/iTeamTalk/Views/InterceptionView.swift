import SwiftUI

struct InterceptionView: View {
    @EnvironmentObject private var model: InterceptionModel
    let userID: Int32

    var body: some View {
        if let streams = model.activeStreams(for: userID) {
            Section("Interception of your activity") {
                if streams.isEmpty {
                    Text("No active interceptions reported")
                        .foregroundStyle(.secondary)
                } else {
                    ForEach(streams) { stream in
                        Label(stream.title, systemImage: "exclamationmark.triangle")
                    }
                }
            }
        }
    }
}

struct InterceptionBanner: View {
    @ObservedObject var model: InterceptionModel

    var body: some View {
        if let notice = model.notice {
            HStack {
                Label(notice, systemImage: "exclamationmark.triangle")
                    .font(.subheadline)
                    .lineLimit(3)
                Spacer()
                Button {
                    model.notice = nil
                } label: {
                    Image(systemName: "xmark.circle.fill")
                        .frame(width: 44, height: 44)
                        .accessibilityLabel("Dismiss")
                }
            }
            .padding(.horizontal)
            .background(.regularMaterial)
            .task(id: notice) {
                try? await Task.sleep(for: .seconds(8))
                if !Task.isCancelled && model.notice == notice { model.notice = nil }
            }
        }
    }
}
