#include <stdio.h>
#include <unistd.h>

int main() {
    char msg[1024];

    printf("%d\n", getpid());
    while (1);
}
