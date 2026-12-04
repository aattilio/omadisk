# Omadisk

![Omadisk drive and partition overview](share/omadisk-preview.png)

Omadisk inspects attached drives, their partition tables and filesystems, and SMART health. It can create a GPT partition table, create and format a partition in the largest free region, format an unmounted partition, and mount or unmount filesystems.

Disk operations use the user session's UDisks service and polkit authorization. The app does not run as root. System drives are protected from destructive actions, and replacing a partition table or formatting a partition requires a confirmation. Omadisk does not provide secure erase or partition deletion yet.

Configure and build it from the monorepo root with `cmake -S . -B build/omadisk -DOMARCHY_APP=omadisk` and `cmake --build build/omadisk`. Runtime dependencies are UDisks 2 and its filesystem utilities; SMART support is provided by UDisks and smartmontools.
