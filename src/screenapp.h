#pragma once

// `omareader screen`, from the command line to its exit status. It shares
// the binary with the ebook reader but none of its session: the process it
// runs in has no library, no window and no statistics.
namespace ScreenApp {
int run(int argc, char *argv[]);
}
