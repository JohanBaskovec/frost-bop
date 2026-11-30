/* Random numbers: PCG32 (Melissa O'Neill, pcg-random.org), the same on every
 * platform. The game seeds it at the start of each level from its virtual
 * clock, so a replay of the same input gets the same numbers. */
#include "game.h"

static uint64_t state, inc;   /* inc: the stream, always odd once seeded */

void rng_seed(uint64_t seed) {   /* PCG's pcg32_srandom_r(seed, 54) */
    state = 0;
    inc = 54u << 1 | 1u;
    rng_next();
    state += seed;
    rng_next();
}

uint32_t rng_next(void) {
    if (!inc) rng_seed(0);
    uint64_t old = state;
    state = old * 6364136223846793005u + inc;
    uint32_t xorshifted = (uint32_t)(((old >> 18) ^ old) >> 27);
    uint32_t rot = (uint32_t)(old >> 59);
    return xorshifted >> rot | xorshifted << ((0u - rot) & 31);
}

/* Daniel Lemire's method: multiply into 64 bits, and draw again in the rare
 * case that would favour some values (what plain `% n` does). */
int rng_below(int n) {
    uint32_t bound = (uint32_t)n;
    uint64_t m = (uint64_t)rng_next() * bound;
    if ((uint32_t)m < bound) {
        uint32_t threshold = (0u - bound) % bound;   /* 2^32 mod bound */
        while ((uint32_t)m < threshold) m = (uint64_t)rng_next() * bound;
    }
    return (int)(m >> 32);
}

uint64_t rng_state(void) { return state; }
