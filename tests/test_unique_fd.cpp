// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

#include "linux_io/unique_fd.hpp"
#include "unit_test/harness.hpp"

#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <utility>

using linux_io::UniqueFd;

namespace {

struct PipePair {
    int rd{-1};
    int wr{-1};
    PipePair() {
        int p[2];
        if (::pipe(p) == 0) {
            rd = p[0];
            wr = p[1];
        }
    }
    ~PipePair() {
        if (rd >= 0) {
            ::close(rd);
        }
        if (wr >= 0) {
            ::close(wr);
        }
    }
    PipePair(const PipePair&) = delete;
    PipePair& operator=(const PipePair&) = delete;
};

bool isClosed(int fd) {
    return ::fcntl(fd, F_GETFD) == -1 && errno == EBADF;
}

} // namespace

TEST_CASE("UniqueFd: по умолчанию владеет невалидным дескриптором", "[unique_fd]") {
    UniqueFd fd;
    REQUIRE(!fd.valid());
    REQUIRE(fd.get() == -1);
    REQUIRE(!static_cast<bool>(fd));
}

TEST_CASE("UniqueFd: принимает владение и закрывает дескриптор при разрушении", "[unique_fd]") {
    PipePair p;
    REQUIRE(p.rd >= 0);
    const int raw = p.rd;
    {
        UniqueFd fd(raw);
        REQUIRE(fd.valid());
        REQUIRE(fd.get() == raw);
        REQUIRE(static_cast<bool>(fd));
        REQUIRE(!isClosed(raw));
    }
    REQUIRE(isClosed(raw));
    p.rd = -1;
}

TEST_CASE("UniqueFd: move-конструктор переносит владение", "[unique_fd]") {
    PipePair p;
    UniqueFd a(p.rd);
    p.rd = -1;
    const int raw = a.get();

    UniqueFd b(std::move(a));
    REQUIRE(!a.valid());
    REQUIRE(a.get() == -1);
    REQUIRE(b.valid());
    REQUIRE(b.get() == raw);
}

TEST_CASE("UniqueFd: move-присваивание закрывает старый ресурс", "[unique_fd]") {
    PipePair p1;
    PipePair p2;
    UniqueFd a(p1.rd);
    p1.rd = -1;
    UniqueFd b(p2.rd);
    p2.rd = -1;
    const int old_fd_of_b = b.get();

    b = std::move(a);
    REQUIRE(!a.valid());
    REQUIRE(b.valid());
    REQUIRE(isClosed(old_fd_of_b));
}

TEST_CASE("UniqueFd: self-move не теряет владение", "[unique_fd]") {
    PipePair p;
    UniqueFd a(p.rd);
    p.rd = -1;
    const int raw = a.get();

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wself-move"
    a = std::move(a);
#pragma GCC diagnostic pop

    REQUIRE(a.valid());
    REQUIRE(a.get() == raw);
    REQUIRE(!isClosed(raw));
}

TEST_CASE("UniqueFd: release возвращает дескриптор без закрытия", "[unique_fd]") {
    PipePair p;
    UniqueFd a(p.rd);
    p.rd = -1;

    const int released = a.release();
    REQUIRE(released != -1);
    REQUIRE(!a.valid());
    REQUIRE(a.get() == -1);
    REQUIRE(!isClosed(released));
    ::close(released);
}

TEST_CASE("UniqueFd: reset закрывает старый и принимает новый", "[unique_fd]") {
    PipePair p1;
    PipePair p2;
    UniqueFd a(p1.rd);
    p1.rd = -1;
    const int old_fd = a.get();

    a.reset(p2.rd);
    p2.rd = -1;

    REQUIRE(a.valid());
    REQUIRE(a.get() != old_fd);
    REQUIRE(isClosed(old_fd));
}

TEST_CASE("UniqueFd: reset() без аргумента закрывает дескриптор", "[unique_fd]") {
    PipePair p;
    UniqueFd a(p.rd);
    p.rd = -1;

    a.reset();
    REQUIRE(!a.valid());
    REQUIRE(a.get() == -1);
}

TEST_CASE("UniqueFd: reset с тем же дескриптором не закрывает его", "[unique_fd]") {
    PipePair p;
    UniqueFd a(p.rd);
    p.rd = -1;
    const int raw = a.get();

    a.reset(raw);

    REQUIRE(a.valid());
    REQUIRE(a.get() == raw);
    REQUIRE(!isClosed(raw));
}
