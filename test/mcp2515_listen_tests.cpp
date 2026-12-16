#include "../examples/1200PT/src/mcp2515_listen.hpp"

#include <cassert>
#include <cstring>

struct FakeSPI
{
    std::uint8_t registers[256] = {};
    std::uint32_t now = 0;
    unsigned delays = 0;
    unsigned transfers = 0;
    std::uint8_t resetStatus = 0x80;
    bool switchMode = true;
    bool corruptTiming = false;
    bool failTransfer = false;

    bool transfer(const std::uint8_t *tx, std::uint8_t *rx, std::size_t length)
    {
        ++transfers;
        if (failTransfer) return false;
        if (tx[0] == 0xC0)
        {
            std::memset(registers, 0, sizeof(registers));
            registers[0x0E] = resetStatus;
            registers[0x0F] = 0x87;
        }
        else if (tx[0] == 0x03)
        {
            for (std::size_t i = 2; i < length; ++i) rx[i] = registers[tx[1] + i - 2];
        }
        else if (tx[0] == 0x02)
        {
            registers[tx[1]] = corruptTiming && tx[1] == 0x2A ? 0 : tx[2];
        }
        else if (tx[0] == 0x05)
        {
            registers[tx[1]] = (registers[tx[1]] & ~tx[2]) | (tx[3] & tx[2]);
            if (tx[1] == 0x0F && switchMode) registers[0x0E] = 0x60;
        }
        else assert(false);
        return true;
    }

    std::uint32_t milliseconds() const { return now; }
    void delay_tick() { ++now; ++delays; }
};

int main()
{
    {
        FakeSPI io;
        MCP2515Listen<FakeSPI> can(io);
        assert(can.initialize());
        assert(io.registers[0x0E] == 0x60);
        assert(io.registers[0x60] == 0x64 && io.registers[0x70] == 0x60);
        unsigned previous = io.transfers;
        assert(can.poll());
        assert(io.transfers == previous + 1);
        io.registers[0x2C] = 3;
        io.registers[0x61] = 0x12;
        io.registers[0x65] = 1;
        io.registers[0x66] = 0xAB;
        io.registers[0x75] = 9; // Invalid DLC must still release the buffer.
        assert(can.poll());
        assert((io.registers[0x2C] & 3) == 0);
    }
    {
        FakeSPI io;
        io.resetStatus = 0xFF;
        MCP2515Listen<FakeSPI> can(io);
        assert(!can.initialize());
        assert(io.transfers == 6);
    }
    {
        FakeSPI io;
        io.resetStatus = 0;
        MCP2515Listen<FakeSPI> can(io);
        assert(!can.initialize());
        assert(io.transfers == 6);
    }
    {
        FakeSPI io;
        io.switchMode = false;
        MCP2515Listen<FakeSPI> can(io);
        assert(!can.initialize());
        assert(io.now == 101 && io.delays == 101);
    }
    {
        FakeSPI io;
        io.corruptTiming = true;
        MCP2515Listen<FakeSPI> can(io);
        assert(!can.initialize());
        assert(io.registers[0x0E] == 0x80);
    }
    {
        FakeSPI io;
        MCP2515Listen<FakeSPI> can(io);
        assert(can.initialize());
        io.failTransfer = true;
        assert(!can.poll());
    }
}
