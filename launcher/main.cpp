#include "launcher/launcher.h"

// every program binary gets this main(); the program itself only defines iw_main()
int main(int argc, char** argv) {
    return launcherMain(argc, argv);
}
