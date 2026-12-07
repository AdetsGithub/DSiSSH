Development ROM loader (GPL-2.0-or-later).

nds_loader_arm9.c/.h: https://github.com/lifehackerhansol/blocksds-hb-menu
revision 650761bc25a39759bae01927e296778782213e1f
bootloader: https://github.com/lifehackerhansol/blocksds-bootloader
revision 27b7bb11cb65baf696164f8701204357aab3faa3
Copyright Michael Chisholm, Dave Murphy and other authors identified in files.
See GPL-2.0.txt and original file headers. Source is included in this directory.

The development editions link this GPL loader and are distributed under GPLv2
or later as combined programs. MIT source files retain their MIT licences.
Normal application builds do not include the loader or development agent.

Local changes: loader header includes its required SDK and bool types. Built with _NO_BOOTSTUB_; this does not overwrite the
console's BOOT.NDS or install the upstream exception/return-to-menu stubs.
The wrapper always passes explicit argv and only launches native-SD paths.
