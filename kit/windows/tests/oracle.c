#include <stdio.h>
extern volatile int out[32];
extern volatile double dout[4];
extern volatile float fout[4];
void guest_start(void);
int main(void) {
    guest_start();
    for (int i = 0; i < 32; i++) printf("out[%d]=%d\n", i, out[i]);
    for (int i = 0; i < 4; i++) printf("dout[%d]=%.17g\n", i, (double)dout[i]);
    for (int i = 0; i < 4; i++) printf("fout[%d]=%.9g\n", i, (double)fout[i]);
    return 0;
}
