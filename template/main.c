#include <stdio.h>
#include <math.h>

int main(void) {
    volatile double x = 3.0;   /* C90: declarations before statements */

    printf("Hello, World!\n");
    printf("%f\n", sqrt(x));
    return 0;
}
