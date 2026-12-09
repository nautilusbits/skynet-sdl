// A deliberate sanitizer trip: proves the sanitizer trees instrument the
// project's code (a wrapper or flag filter that skips files would let it
// pass silently). Not a test of the game; run by san-tests.sh trip, which
// expects a report.
//
//   san_trip heap   heap read past the end (ASan)
//   san_trip race   two threads write one int (TSan)

#include <cstdio>
#include <cstring>
#include <memory>
#include <thread>

namespace {

constexpr int heap_size = 8;

int heap_overflow() {
    const std::unique_ptr<int[]> values = std::make_unique<int[]>(heap_size);
    // volatile: the compiler must not fold the read away.
    volatile int past = heap_size;
    return values[past];
}

int data_race() {
    int shared = 0;
    std::thread other([&shared] { ++shared; });
    ++shared;
    other.join();
    return shared;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::strcmp(argv[1], "heap") == 0) {
        return heap_overflow();
    }
    if (argc == 2 && std::strcmp(argv[1], "race") == 0) {
        return data_race();
    }

    std::fprintf(stderr, "usage: san_trip heap|race\n");
    return 2;
}
