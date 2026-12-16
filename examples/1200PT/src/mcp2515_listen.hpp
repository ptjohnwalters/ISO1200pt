#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>

#ifndef ENABLE_TX
#define ENABLE_TX 0
#endif
#if ENABLE_TX != 0
#error "This firmware is listen-only; ENABLE_TX must be 0"
#endif

// IO supplies bounded SPI transfers, a millisecond clock, and a one-tick delay.
template<typename IO>
class MCP2515Listen
{
public:
    explicit MCP2515Listen(IO &io) : io(io) {}

    bool initialize()
    {
        const std::uint8_t reset[] = { 0xC0 };
        if (!io.transfer(reset, nullptr, sizeof(reset))) return false;
        io.delay_tick();

        std::uint8_t status = 0;
        if (!read(0x0E, &status, 1)) return false;
        std::printf("CANSTAT after reset=0x%02X (expected 0x80)\n", status);
        const std::uint8_t registers[] = { 0x0F, 0x2A, 0x29, 0x28 };
        const char *names[] = { "CANCTRL", "CNF1", "CNF2", "CNF3" };
        for (std::size_t i = 0; i < 4; ++i)
        {
            std::uint8_t value = 0;
            if (!read(registers[i], &value, 1)) return false;
            std::printf("%s after reset=0x%02X\n", names[i], value);
        }
        if ((status == 0x00) || (status == 0xFF))
        {
            std::printf("MCP2515 not responding: check power, level shifter and wiring\n");
            return false;
        }
        if ((status & 0xE0) != 0x80)
        {
            std::printf("ERROR: MCP2515 did not enter configuration mode after reset\n");
            return false;
        }

        std::printf("Using MCP2515 bit timing CNF1=0x80 CNF2=0xE5 CNF3=0x83\n");
        if (!write(0x2A, 0x80) || !write(0x29, 0xE5) || !write(0x28, 0x83) ||
            !write(0x60, 0x64) || !write(0x70, 0x60)) return false;
        for (std::size_t i = 1; i < 4; ++i)
        {
            std::uint8_t value = 0;
            if (!read(registers[i], &value, 1)) return false;
            std::printf("%s configured=0x%02X\n", names[i], value);
            const std::uint8_t expected[] = { 0, 0x80, 0xE5, 0x83 };
            if (value != expected[i])
            {
                std::printf("ERROR: MCP2515 bit timing readback mismatch\n");
                return false;
            }
        }
        if (!modify(0x0F, 0xE0, 0x60)) return false;
        const std::uint32_t start = io.milliseconds();
        do
        {
            if (!read(0x0E, &status, 1)) return false;
            if ((status & 0xE0) == 0x60)
            {
                std::printf("CANSTAT after listen-only request=0x%02X (expected mode 0x60)\n", status);
                return true;
            }
            io.delay_tick();
        } while (io.milliseconds() - start < 100);
        std::printf("CANSTAT after listen-only request=0x%02X (expected mode 0x60)\n", status);
        std::printf("ERROR: MCP2515 did not enter listen-only mode\n");
        return false;
    }

    // Read each buffer at most once per poll; never wait for an INT pin or a frame.
    bool poll()
    {
        std::uint8_t flags = 0;
        if (!read(0x2C, &flags, 1)) return false;
        for (std::uint8_t index = 0; index < 2; ++index)
        {
            const std::uint8_t mask = 1U << index;
            if ((flags & mask) == 0) continue;
            std::uint8_t buffer[14] = {};
            if (!read(index == 0 ? 0x60 : 0x70, buffer, sizeof(buffer)) ||
                !modify(0x2C, mask, 0)) return false;
            const std::uint8_t *frame = buffer + 1;
            const bool extended = (frame[1] & 0x08) != 0;
            const bool remote = (buffer[0] & 0x08) != 0;
            std::uint32_t id = (static_cast<std::uint32_t>(frame[0]) << 3) | (frame[1] >> 5);
            if (extended)
            {
                id = (id << 18) | (static_cast<std::uint32_t>(frame[1] & 0x03) << 16) |
                     (static_cast<std::uint32_t>(frame[2]) << 8) | frame[3];
            }
            const std::uint8_t length = frame[4] & 0x0F;
            if (length > 8)
            {
                std::printf("ERROR: MCP2515 received invalid DLC %u\n", length);
                continue;
            }
            std::printf("CAN %s ID=0x%08lX DLC=%u%s", extended ? "extended" : "standard",
                        static_cast<unsigned long>(id), length, remote ? " RTR" : "");
            if (!remote)
            {
                for (std::uint8_t i = 0; i < length; ++i) std::printf(" %02X", frame[5 + i]);
            }
            std::printf("\n");
        }
        return true;
    }

private:
    bool read(std::uint8_t address, std::uint8_t *data, std::size_t length)
    {
        std::uint8_t tx[16] = { 0x03, address };
        std::uint8_t rx[16] = {};
        if (!io.transfer(tx, rx, length + 2)) return false;
        for (std::size_t i = 0; i < length; ++i) data[i] = rx[i + 2];
        return true;
    }

    bool write(std::uint8_t address, std::uint8_t value)
    {
        const std::uint8_t tx[] = { 0x02, address, value };
        return io.transfer(tx, nullptr, sizeof(tx));
    }

    bool modify(std::uint8_t address, std::uint8_t mask, std::uint8_t value)
    {
        const std::uint8_t tx[] = { 0x05, address, mask, value };
        return io.transfer(tx, nullptr, sizeof(tx));
    }

    IO &io;
};
