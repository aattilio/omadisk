import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: window
    width: 1180
    height: 800
    minimumWidth: 760
    minimumHeight: 560
    visible: true
    title: qsTr("Omadisk — Disks")
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    property string formattingPath: ""
    property string formattingDevice: ""
    property string formattingLabel: ""
    property string partitionLabel: ""
    property string partitionFilesystem: "ext4"
    property string pendingAction: ""

    header: ToolBar {
        Material.background: theme.darkBackground
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 12
            Label {
                text: qsTr("Omadisk")
                font.pixelSize: 20 * theme.textScale
                font.bold: true
            }
            Item { Layout.fillWidth: true }
            Label {
                Layout.maximumWidth: 560
                text: backend.status
                elide: Text.ElideRight
                opacity: 0.75
            }
            ToolButton {
                text: qsTr("Refresh")
                enabled: !backend.busy
                onClicked: backend.refresh()
            }
        }
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: window.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            anchors.fill: parent
            spacing: 0

            Rectangle {
                Layout.preferredWidth: Math.min(310, Math.max(220, window.width * 0.27))
                Layout.fillHeight: true
                color: theme.darkBackground

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 12

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Storage devices")
                        font.pixelSize: 18 * theme.textScale
                        font.bold: true
                        wrapMode: Text.Wrap
                    }

                    ListView {
                        id: driveList
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 8
                        model: backend.drives
                        delegate: Button {
                            id: driveButton
                            required property var modelData
                            width: driveList.width
                            height: 76
                            flat: true
                            highlighted: backend.selectedPath === modelData.objectPath
                            onClicked: backend.selectedPath = modelData.objectPath
                            contentItem: ColumnLayout {
                                spacing: 3
                                Label {
                                    Layout.fillWidth: true
                                    text: modelData.model || modelData.device || qsTr("Unknown drive")
                                    elide: Text.ElideRight
                                    font.bold: true
                                    color: driveButton.highlighted ? theme.accentForeground : theme.foreground
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: (modelData.device || "") + " · " + (modelData.sizeText || "")
                                    elide: Text.ElideRight
                                    opacity: 0.72
                                    color: driveButton.highlighted ? theme.accentForeground : theme.foreground
                                }
                                Label {
                                    Layout.fillWidth: true
                                    visible: modelData.system
                                    text: qsTr("System drive")
                                    color: theme.yellow
                                    font.pixelSize: 12 * theme.textScale
                                }
                            }
                        }
                        Label {
                            anchors.centerIn: parent
                            visible: driveList.count === 0
                            text: qsTr("No drives found")
                            opacity: 0.65
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Disk changes use UDisks and your desktop's authorization prompt.")
                        wrapMode: Text.Wrap
                        opacity: 0.65
                        font.pixelSize: 12 * theme.textScale
                    }
                }
            }

            ScrollView {
                id: detailsScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                padding: 24
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                visible: backend.selectedDrive.objectPath !== undefined

                ColumnLayout {
                    width: detailsScroll.availableWidth
                    spacing: 16

                    ColumnLayout {
                        Layout.fillWidth: true
                        Label {
                            Layout.fillWidth: true
                            text: backend.selectedDrive.model || qsTr("Unknown drive")
                            font.pixelSize: 26 * theme.textScale
                            font.bold: true
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            text: backend.selectedDrive.system ? qsTr("Protected system drive") : qsTr("Data drive")
                            color: backend.selectedDrive.system ? theme.yellow : theme.green
                            wrapMode: Text.Wrap
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: [backend.selectedDrive.vendor, backend.selectedDrive.device,
                               backend.selectedDrive.sizeText, backend.selectedDrive.connectionBus]
                              .filter(function (value) { return value && value.length > 0 }).join(" · ")
                        opacity: 0.72
                        elide: Text.ElideRight
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: healthColumn.implicitHeight + 28
                        color: theme.darkBackground
                        radius: theme.radius

                        ColumnLayout {
                            id: healthColumn
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 10
                            Flow {
                                Layout.fillWidth: true
                                spacing: 8
                                Label { text: qsTr("Drive health"); font.bold: true; font.pixelSize: 18 * theme.textScale }
                                ToolButton {
                                    text: qsTr("Update SMART")
                                    enabled: !backend.demoMode && backend.selectedDrive.smartSupported && !backend.busy
                                    onClicked: backend.refreshSmart()
                                }
                                Button {
                                    text: qsTr("Short self-test")
                                    enabled: !backend.demoMode && backend.selectedDrive.smartSupported && !backend.busy
                                    onClicked: window.pendingAction = "smart-test"
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                text: !backend.selectedDrive.smartSupported ? qsTr("SMART unavailable") :
                                      backend.selectedDrive.smartUpdated === 0 ? qsTr("SMART data has not been read") :
                                      backend.selectedDrive.smartFailing ? qsTr("SMART reports a failing drive") : qsTr("SMART status is healthy")
                                color: backend.selectedDrive.smartFailing ? theme.red : theme.foreground
                                wrapMode: Text.Wrap
                            }
                            Flow {
                                Layout.fillWidth: true
                                spacing: 20
                                Label {
                                    visible: backend.selectedDrive.smartUpdated > 0
                                    text: qsTr("Temperature: %1 °C").arg(Math.round(backend.selectedDrive.smartTemperature - 273.15))
                                }
                                Label {
                                    visible: backend.selectedDrive.smartPowerOnHours > 0
                                    text: qsTr("Power on: %1 hours").arg(backend.selectedDrive.smartPowerOnHours)
                                }
                                Label {
                                    visible: backend.selectedDrive.smartBadSectors >= 0
                                    text: qsTr("Bad sectors: %1").arg(backend.selectedDrive.smartBadSectors)
                                }
                                Label {
                                    visible: backend.selectedDrive.smartSelftestStatus
                                    text: qsTr("Last self-test: %1").arg(backend.selectedDrive.smartSelftestStatus)
                                }
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Label { Layout.fillWidth: true; text: qsTr("Partitions"); font.bold: true; font.pixelSize: 20 * theme.textScale }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 8
                            Button {
                                text: qsTr("Create partition table…")
                                enabled: !backend.demoMode && backend.systemProtectionAvailable && !backend.selectedDrive.system && backend.selectedDrive.canPartition && !backend.busy
                                onClicked: window.pendingAction = "partition-table"
                            }
                            Button {
                                text: qsTr("Create partition…")
                                enabled: !backend.demoMode && backend.systemProtectionAvailable && !backend.selectedDrive.system && backend.selectedDrive.canPartition && backend.selectedDrive.partitionTable && !backend.busy
                                onClicked: partitionDialog.open()
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: emptyPartitions.visible ? 76 : partitionList.contentHeight + 16
                        color: theme.darkBackground
                        radius: theme.radius

                        Label {
                            id: emptyPartitions
                            anchors.centerIn: parent
                            visible: backend.partitions.length === 0
                            text: backend.selectedDrive.partitionTable ? qsTr("No partitions on this drive") : qsTr("No partition table found")
                            opacity: 0.65
                        }

                        ListView {
                            id: partitionList
                            anchors.fill: parent
                            anchors.margins: 8
                            visible: backend.partitions.length > 0
                            interactive: false
                            model: backend.partitions
                            delegate: Rectangle {
                                id: partitionCard
                                required property var modelData
                                width: partitionList.width
                                height: 136
                                color: theme.darkBackground
                                radius: Math.max(0, theme.radius - 3)

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    spacing: 16

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Label {
                                            Layout.fillWidth: true
                                            text: (partitionCard.modelData.label || partitionCard.modelData.device) + " · " + partitionCard.modelData.sizeText
                                            font.bold: true
                                            elide: Text.ElideRight
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            text: [partitionCard.modelData.filesystem || qsTr("Unknown filesystem"), partitionCard.modelData.uuid]
                                                  .filter(function (value) { return value && value.length > 0 }).join(" · ")
                                            opacity: 0.7
                                            elide: Text.ElideRight
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            text: partitionCard.modelData.mountPoints.length ? partitionCard.modelData.mountPoints.join(", ") : qsTr("Not mounted")
                                            opacity: 0.7
                                            elide: Text.ElideMiddle
                                        }
                                    }

                                    ColumnLayout {
                                        Button {
                                            Layout.fillWidth: true
                                            text: partitionCard.modelData.mountPoints.length ? qsTr("Unmount") : qsTr("Mount")
                                            visible: partitionCard.modelData.mountable
                                            enabled: !backend.demoMode && !backend.busy
                                            onClicked: partitionCard.modelData.mountPoints.length ?
                                                           backend.unmountPartition(partitionCard.modelData.objectPath) :
                                                           backend.mountPartition(partitionCard.modelData.objectPath)
                                        }
                                        Button {
                                            Layout.fillWidth: true
                                            text: qsTr("Format…")
                                            enabled: !backend.demoMode && backend.systemProtectionAvailable && !backend.selectedDrive.system && partitionCard.modelData.mountPoints.length === 0 && !backend.busy
                                            onClicked: {
                                                window.formattingPath = partitionCard.modelData.objectPath
                                                window.formattingDevice = partitionCard.modelData.device
                                                window.formattingLabel = partitionCard.modelData.label
                                                formatDialog.open()
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        visible: backend.selectedDrive.serial
                        text: qsTr("Serial number: %1").arg(backend.selectedDrive.serial)
                        opacity: 0.55
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: backend.drives.length === 0
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Connect a drive or check that UDisks is running.")
                    opacity: 0.7
                }
                Button {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Refresh")
                    onClicked: backend.refresh()
                }
            }
        }
    }

    Dialog {
        id: partitionDialog
        title: qsTr("Create a partition")
        modal: true
        anchors.centerIn: Overlay.overlay
        standardButtons: Dialog.Cancel | Dialog.Ok
        onAccepted: backend.createPartition(newPartitionFilesystem.currentText, newPartitionLabel.text)
        contentItem: ColumnLayout {
            spacing: 12
            Label {
                Layout.maximumWidth: 380
                text: qsTr("Omadisk will use the largest free area on this drive and format the new partition.")
                wrapMode: Text.Wrap
            }
            TextField {
                id: newPartitionLabel
                Layout.fillWidth: true
                placeholderText: qsTr("Partition label (optional)")
            }
            ComboBox {
                id: newPartitionFilesystem
                Layout.fillWidth: true
                model: ["ext4", "btrfs", "xfs", "vfat"]
            }
        }
    }

    Dialog {
        id: formatDialog
        title: qsTr("Format %1").arg(window.formattingDevice)
        modal: true
        anchors.centerIn: Overlay.overlay
        standardButtons: Dialog.Cancel | Dialog.Ok
        onAccepted: backend.formatPartition(window.formattingPath, formatFilesystem.currentText, formatLabel.text)
        contentItem: ColumnLayout {
            spacing: 12
            Label {
                Layout.maximumWidth: 400
                text: qsTr("Formatting erases all files on this partition. This cannot be undone.")
                wrapMode: Text.Wrap
            }
            TextField {
                id: formatLabel
                Layout.fillWidth: true
                text: window.formattingLabel
                placeholderText: qsTr("Partition label (optional)")
            }
            ComboBox {
                id: formatFilesystem
                Layout.fillWidth: true
                model: ["ext4", "btrfs", "xfs", "vfat", "ntfs"]
            }
        }
    }

    Dialog {
        id: confirmDialog
        title: window.pendingAction === "partition-table" ? qsTr("Replace partition table?") : qsTr("Start SMART self-test?")
        modal: true
        anchors.centerIn: Overlay.overlay
        standardButtons: Dialog.Cancel | Dialog.Yes
        onAccepted: {
            if (window.pendingAction === "partition-table")
                backend.createPartitionTable()
            else if (window.pendingAction === "smart-test")
                backend.startSmartTest("short")
            window.pendingAction = ""
        }
        onRejected: window.pendingAction = ""
        contentItem: Label {
            width: 420
            text: window.pendingAction === "partition-table" ?
                  qsTr("This erases the partition table and all data on %1. The system drive cannot be changed here.").arg(backend.selectedDrive.device) :
                  qsTr("The short self-test reads the drive and may take several minutes.")
            wrapMode: Text.Wrap
        }
    }

    onPendingActionChanged: {
        if (pendingAction === "partition-table" || pendingAction === "smart-test")
            confirmDialog.open()
    }

    Shortcut { sequence: "R"; onActivated: backend.refresh() }
    Shortcut {
        sequence: "Ctrl+N"
        enabled: !backend.demoMode && backend.systemProtectionAvailable && !backend.selectedDrive.system && backend.selectedDrive.canPartition && backend.selectedDrive.partitionTable
        onActivated: partitionDialog.open()
    }
    Shortcut {
        sequence: "Ctrl+Shift+N"
        enabled: !backend.demoMode && backend.systemProtectionAvailable && !backend.selectedDrive.system && backend.selectedDrive.canPartition
        onActivated: window.pendingAction = "partition-table"
    }
    Shortcut { sequence: "Ctrl+Q"; onActivated: Qt.quit() }
}
