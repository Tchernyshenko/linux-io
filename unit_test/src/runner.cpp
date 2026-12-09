// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

#include "unit_test/harness.hpp"

#include <cstdio>
#include <cstring>
#include <exception>
#include <string>

namespace unit_test {

std::vector<TestCase>& registry() {
    static std::vector<TestCase> cases;
    return cases;
}

namespace {

bool wantsXml(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "-r") == 0 && i + 1 < argc && std::strcmp(argv[i + 1], "xml") == 0) {
            return true;
        }
        if (std::strncmp(argv[i], "-rxml", 5) == 0 || std::strcmp(argv[i], "--reporter=xml") == 0) {
            return true;
        }
    }
    return false;
}

bool wantsListTests(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--list-tests") == 0 || std::strcmp(argv[i], "-l") == 0 ||
            std::strcmp(argv[i], "--list-test-names-only") == 0) {
            return true;
        }
    }
    return false;
}

std::string xmlEscape(const char* text) {
    std::string out;
    for (const char* p = text; *p != '\0'; ++p) {
        switch (*p) {
        case '&':
            out += "&amp;";
            break;
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        case '"':
            out += "&quot;";
            break;
        default:
            out += *p;
            break;
        }
    }
    return out;
}

int runPlain() {
    int failed = 0;
    for (const auto& test_case : registry()) {
        std::printf("[ RUN ] %s\n", test_case.name);
        try {
            test_case.fn();
            std::printf("[ PASS ] %s\n", test_case.name);
        } catch (const std::exception& ex) {
            std::fprintf(stderr, "[ FAIL ] %s: %s\n", test_case.name, ex.what());
            ++failed;
        } catch (...) {
            std::fprintf(stderr, "[ FAIL ] %s: unknown exception\n", test_case.name);
            ++failed;
        }
    }
    std::printf("%zu tests, %d failed\n", registry().size(), failed);
    return failed == 0 ? 0 : 1;
}

int runXml(const char* suite_name) {
    int failed = 0;
    std::printf("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
    std::printf("<Catch2TestRun name=\"%s\" rng-seed=\"0\" catch2-version=\"3.0-compat\">\n", suite_name);

    for (const auto& test_case : registry()) {
        const std::string name = xmlEscape(test_case.name);
        std::printf("  <TestCase name=\"%s\">\n", name.c_str());
        try {
            test_case.fn();
            std::printf("    <OverallResult success=\"true\"/>\n");
        } catch (const std::exception& ex) {
            ++failed;
            const std::string message = xmlEscape(ex.what());
            std::printf("    <OverallResult success=\"false\"/>\n");
            std::printf("    <Expression success=\"false\" type=\"REQUIRE\">\n");
            std::printf("      <Original>%s</Original>\n", message.c_str());
            std::printf("      <Expanded>%s</Expanded>\n", message.c_str());
            std::printf("    </Expression>\n");
        } catch (...) {
            ++failed;
            std::printf("    <OverallResult success=\"false\"/>\n");
        }
        std::printf("  </TestCase>\n");
    }

    std::printf("  <OverallResults successes=\"%zu\" failures=\"%d\" expectedFailures=\"0\"/>\n",
                registry().size() - static_cast<size_t>(failed),
                failed);
    std::printf("</Catch2TestRun>\n");
    return failed == 0 ? 0 : 1;
}

} // namespace

int run(int argc, char** argv, const char* suite_name) {
    if (wantsListTests(argc, argv)) {
        for (const auto& test_case : registry()) {
            std::printf("%s\n", test_case.name);
        }
        return 0;
    }
    if (wantsXml(argc, argv)) {
        return runXml(suite_name != nullptr ? suite_name : "tests");
    }
    return runPlain();
}

} // namespace unit_test
