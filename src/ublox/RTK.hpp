/*
 * Jimmy Paputto 2025
 */

#ifndef JP_RTK_HPP_
#define JP_RTK_HPP_

#include <cstdint>
#include <optional>
#include <stop_token>
#include <vector>


namespace JimmyPaputto
{

class IBase
{
public:
    virtual std::vector<std::vector<uint8_t>> getCorrections() const = 0;
    virtual std::optional<std::vector<std::vector<uint8_t>>>
        waitAndGetFreshCorrections(std::stop_token stop = {}) const = 0;
    virtual std::vector<uint8_t> getRtcm3Frame(const uint16_t id) const = 0;

    virtual ~IBase() = default;
};

class IRover
{
public:
    virtual void applyCorrections(
        const std::vector<std::vector<uint8_t>>& corrections) = 0;

    virtual ~IRover() = default;
};

class IRtk
{
public:
    virtual IBase* base() = 0;
    virtual IRover* rover() = 0;

    virtual ~IRtk() = default;
};

}  // JimmyPaputto

#endif  // JP_RTK_HPP_
