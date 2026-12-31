#include "lazy_stack.h"

#include <stdio.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "lazy stack contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

#define KIB (size_t)1024
#define MIB (KIB * 1024)

int main(void) {
    const size_t console_limit = LAB_LAZY_STACK_CONSOLE_LIMIT;
    const size_t guest_request = LAB_LAZY_STACK_GUEST_REQUEST_LIMIT;
    LabLazyStack stack;

    CHECK(!lab_lazy_stack_create(NULL, 1 * MIB, console_limit));
    CHECK(!lab_lazy_stack_create(&stack, 0, console_limit));
    CHECK(!lab_lazy_stack_create(&stack, 1 * MIB + 1, console_limit));
    CHECK(!lab_lazy_stack_create(&stack, console_limit + LAB_LAZY_STACK_CHUNK,
        console_limit));
    CHECK(!stack.active);

    // The reference guest request exceeds the lab's 64 MiB console limit.
    CHECK(!lab_lazy_stack_create(&stack, guest_request, console_limit));
    CHECK(!stack.active && !stack.reserved_bytes && !stack.committed_bytes);
    CHECK(!lab_lazy_stack_touch(&stack, 1, 1));

    // Raising the limit admits the same request with 256 KiB committed.
    CHECK(lab_lazy_stack_create(&stack, guest_request, guest_request));
    CHECK(stack.active && stack.lazy && stack.reserved_bytes == guest_request);
    CHECK(stack.committed_bytes == 256 * KIB
        && stack.committed_chunks == 256 * KIB / LAB_LAZY_STACK_CHUNK);
    puts("PASS lazy stack request limit and 256 MiB admission");
    lab_lazy_stack_release(&stack);
    CHECK(!stack.active && !stack.committed_bytes && !stack.committed_chunks);

    // A 16 MiB request stays fully committed; a 64 MiB request starts lazy.
    CHECK(lab_lazy_stack_create(&stack, 16 * MIB, console_limit));
    CHECK(!stack.lazy && stack.committed_bytes == 16 * MIB);
    CHECK(lab_lazy_stack_touch(&stack, 16 * MIB, 1));
    CHECK(stack.committed_bytes == 16 * MIB);
    lab_lazy_stack_release(&stack);

    CHECK(lab_lazy_stack_create(&stack, console_limit, console_limit));
    CHECK(stack.active && stack.lazy && stack.reserved_bytes == 64 * MIB
        && stack.committed_bytes == 256 * KIB);
    const size_t lazy_initial = stack.committed_bytes;

    // Use inside the initial top region does not add backing.
    CHECK(lab_lazy_stack_touch(&stack, KIB, 64));
    CHECK(lab_lazy_stack_touch(&stack, 256 * KIB, 1));
    CHECK(stack.committed_bytes == 256 * KIB);

    // Use just below the initial region commits the next 64 KiB chunk,
    // including the skipped part above it.
    CHECK(lab_lazy_stack_touch(&stack, 300 * KIB, 8 * KIB));
    CHECK(stack.committed_chunks == 5 && stack.committed_bytes == 320 * KIB);
    const size_t lazy_touched = stack.committed_bytes;

    // A deep probe commits every chunk above it; the top guard is not
    // reachable and the low end of the stack stays inside the reservation.
    lab_lazy_stack_release(&stack);
    CHECK(lab_lazy_stack_create(&stack, console_limit, console_limit));
    CHECK(lab_lazy_stack_touch(&stack, 4 * MIB + 32 * KIB, 1));
    CHECK(stack.committed_bytes == 4 * MIB + 64 * KIB);
    CHECK(lab_lazy_stack_touch(&stack, 64 * MIB, 1));
    CHECK(stack.committed_bytes == 64 * MIB && stack.committed_chunks
        == console_limit / LAB_LAZY_STACK_CHUNK);

    // Invalid and dangling use leaves committed backing unchanged.
    CHECK(!lab_lazy_stack_touch(&stack, 0, 1));
    CHECK(!lab_lazy_stack_touch(&stack, 4, 8));
    CHECK(!lab_lazy_stack_touch(&stack, 64 * MIB + 1, 1));
    CHECK(!lab_lazy_stack_touch(&stack, 64 * MIB, 0));
    CHECK(!lab_lazy_stack_touch(NULL, 1, 1));
    CHECK(stack.committed_bytes == 64 * MIB);
    lab_lazy_stack_release(&stack);
    CHECK(!lab_lazy_stack_touch(&stack, 1, 1));
    puts("PASS lazy stack chunk growth, full-commit small stack and reuse refusal");

    // Reuse the same struct after release.
    CHECK(lab_lazy_stack_create(&stack, 8 * MIB, 16 * MIB));
    CHECK(stack.active && !stack.lazy && stack.committed_bytes == 8 * MIB);
    lab_lazy_stack_release(&stack);
    printf("PASS lazy stack contract: console_limit=%zu initial=%zu threshold=%zu "
        "lazy_64m=%zu lazy_touched=%zu eager_16m=%zu rejected_256m=1\n",
        console_limit, (size_t)LAB_LAZY_STACK_INITIAL_COMMIT,
        (size_t)LAB_LAZY_STACK_LAZY_THRESHOLD, lazy_initial, lazy_touched,
        (size_t)(16 * MIB));
    return 0;
}
