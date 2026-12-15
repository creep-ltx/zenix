#include <stdio.h>
static int sq(int x) { int y = x * x; return y; }
int main(void)
{
    int i, s = 0;
    for (i = 0; i < 3; i++)
        s += sq(i);
    printf("sum %d\n", s);
    return s;
}
