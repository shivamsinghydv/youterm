#pragma once

namespace ytmp {

class UI {
public:
    virtual ~UI() = default;
    virtual void run() = 0;
    virtual void stop() = 0;
};

} // namespace ytmp
