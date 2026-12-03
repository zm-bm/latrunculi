#include <gtest/gtest.h>

#include "core/attacks.hpp"

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    attacks::init();
    return RUN_ALL_TESTS();
}
