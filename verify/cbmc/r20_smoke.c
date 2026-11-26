/* R20 smoke test: confirms that the CBMC installation proves a true
 * property and refutes a false one.  -DSMOKE_FAIL selects the false one. */
#include <assert.h>

unsigned int nondet_uint(void);

int main(void)
{
    unsigned int x = nondet_uint();
    __CPROVER_assume(x < 100u);
    unsigned int y = x + 1u;
#ifdef SMOKE_FAIL
    assert(y < 100u);   /* false for x == 99 */
#else
    assert(y <= 100u);  /* true */
#endif
    return 0;
}
