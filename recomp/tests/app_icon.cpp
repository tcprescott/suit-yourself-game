#include <cstdio>
#include <cstdlib>

#include "fs_app_icon.h"

// app_icon SIZE: writes our icon to the output as a PAM picture.
int main(int, char** arguments) {
    const FsIconArt::Picture icon = FsAppIcon::Draw(std::atoi(arguments[1]));
    if (icon.width == 0) return 1;
    std::printf("P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", icon.width, icon.height);
    std::fwrite(icon.rgba.data(), 1, icon.rgba.size(), stdout);
}
