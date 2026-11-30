#include <stdio.h>
#include <stdlib.h> // for srand
#include <time.h> // for time


#define MAX_RANGE 27

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Did not provide length of key.\n");
    }
    srand(time(NULL));
    int random;
    // TODO: replace atoi with strtol
    int num_keys = atoi(argv[1]);

    char key_letters[num_keys + 1];

    for (int i =0; i < num_keys; i++) {
        random = rand() % MAX_RANGE;
        if (random == 26) {
            random = -33;
        }
        // printf("%d\n", random);
        key_letters[i] = 'A' + random;
        fprintf(stdout, "%c ",key_letters[i]);
    }
    key_letters[num_keys] = '\n';
    fprintf(stdout, "%c", key_letters[num_keys]);

    return 0;
}