#pragma once

#include <memory>
#include <string>

namespace riscv32
{
class Machine;

class DisplayWindow
{
  public:
    DisplayWindow();
    ~DisplayWindow();

    DisplayWindow(const DisplayWindow&) = delete;
    DisplayWindow& operator=(const DisplayWindow&) = delete;

    bool open(Machine& machine, std::string& error);
    bool update(const Machine& machine, bool forceRedraw = false);
    void showStopped();

  private:
    class Implementation;
    std::unique_ptr<Implementation> _implementation;
};
} // namespace riscv32
