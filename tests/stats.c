/* Include CLI implementation so the private statistics formatter can be
 * exercised with deterministic synthetic input, without instrument access. */
#define main mso19_cli_main
#include "../cli/main.c"
#undef main

int main(void)
{
    mso19_sample samples[MSO19_SAMPLES] = {0};
    for (unsigned i = 0; i < MSO19_SAMPLES; i++) {
        samples[i].analog_raw = (uint16_t)i;
        samples[i].digital = (uint8_t)i;
    }
    print_stats(samples, 512);
    return 0;
}
