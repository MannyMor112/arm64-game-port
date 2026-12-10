#include "cd_rt.h"
int main(int argc, char **argv, char **envp) {
    if (cd_env_on("RECOMP_EARLY")) cd_raw_str("[early] main() entered\n");
    return cd_run_x86_start(argc, argv, envp);
}
