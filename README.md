# Omadisk

![Omadisk drive and partition overview](share/omadisk-preview.png)

Omadisk inspects attached drives, their partition tables and filesystems, and SMART health. It can create a GPT partition table, create and format a partition in the largest free region, format an unmounted partition, and mount or unmount filesystems.

Disk operations use the user session's UDisks service and polkit authorization. The app does not run as root. System-drive protection follows the root filesystem's backing-device chain and all devices in a root Btrfs filesystem. If that chain cannot be resolved to a UDisks drive, destructive actions are disabled for every drive. Replacing a partition table or formatting a partition requires a confirmation. Omadisk does not provide secure erase or partition deletion yet.

Build and test from this repository's root:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
```

Runtime dependencies are UDisks 2 and its filesystem utilities; SMART support is provided by UDisks and smartmontools.
