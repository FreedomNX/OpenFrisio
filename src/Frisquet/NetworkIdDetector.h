#pragma once

#include <math.h>
#include "../RadioCrc.h"
#include "BoilerIdentity.h"

// Cherche le NetworkID dans une capture calée sur le préambule : la trame y
// commence à un bit inconnu. Sur l'air : préambule, NetworkID, longueur,
// données, CRC. Le CRC ne couvre pas le NetworkID, d'où les deux observations.
class NetworkIdDetector {
public:
    static constexpr size_t ID_LENGTH = 4;
    static constexpr size_t MAX_CANDIDATES = 8;
    static constexpr uint8_t REQUIRED_SIGHTINGS = 2;

    struct Candidate {
        uint8_t id[ID_LENGTH] = {};
        uint8_t boiler = 0;
        uint8_t satellite = 0;
        uint8_t sightings = 0;
        float rssi = NAN;
    };

    void reset() { *this = NetworkIdDetector(); }
    size_t count() const { return _count; }
    const Candidate& candidate(size_t index) const { return _candidates[index]; }

    // Retourne le candidat confirmé par cette capture, sinon nullptr.
    const Candidate* observe(const uint8_t* capture, size_t length, float rssi) {
        Candidate found;
        if (!findFrame(capture, length, found)) return nullptr;
        Candidate* known = remember(found);
        if (!known) return nullptr;
        known->rssi = rssi;
        if (known->sightings < REQUIRED_SIGHTINGS) ++known->sightings;
        return known->sightings >= REQUIRED_SIGHTINGS ? known : nullptr;
    }

    static bool findFrame(const uint8_t* capture, size_t length, Candidate& found) {
        const size_t bits = length * 8;
        const size_t shortest = (ID_LENGTH + 1 + RadioCrc::HEADER_LENGTH + 2) * 8;
        for (size_t start = 0; start + shortest <= bits; ++start) {
            const size_t frame = start + ID_LENGTH * 8;
            const size_t payload = byteAt(capture, frame);
            if (payload < RadioCrc::HEADER_LENGTH || payload > RadioCrc::MAX_PAYLOAD) continue;
            if (frame + (payload + 3) * 8 > bits) continue;
            const uint8_t destination = byteAt(capture, frame + 8);
            const uint8_t source = byteAt(capture, frame + 16);
            const bool toBoiler = BoilerIdentity::valid(destination) && isSatellite(source);
            if (!toBoiler && !(isSatellite(destination) && BoilerIdentity::valid(source))) continue;
            uint8_t raw[RadioCrc::MAX_PAYLOAD + 3];
            for (size_t i = 0; i < payload + 3; ++i) raw[i] = byteAt(capture, frame + i * 8);
            if (!RadioCrc::valid(raw, payload)) continue;
            for (size_t i = 0; i < ID_LENGTH; ++i) found.id[i] = byteAt(capture, start + i * 8);
            if (isBroadcast(found.id)) continue;
            found.boiler = toBoiler ? destination : source;
            found.satellite = toBoiler ? source : destination;
            return true;
        }
        return false;
    }

private:
    static bool isSatellite(uint8_t address) { return address >= 0x08 && address <= 0x0A; }
    static bool isBroadcast(const uint8_t* id) {
        return id[0] == 0xFF && id[1] == 0xFF && id[2] == 0xFF && id[3] == 0xFF;
    }

    static uint8_t byteAt(const uint8_t* data, size_t bit) {
        const size_t shift = bit % 8;
        const uint8_t* bytes = data + bit / 8;
        return shift ? static_cast<uint8_t>((bytes[0] << shift) | (bytes[1] >> (8 - shift))) : bytes[0];
    }

    Candidate* remember(const Candidate& found) {
        for (size_t i = 0; i < _count; ++i) {
            if (memcmp(_candidates[i].id, found.id, ID_LENGTH) == 0) return &_candidates[i];
        }
        if (_count == MAX_CANDIDATES) return nullptr;
        _candidates[_count] = found;
        return &_candidates[_count++];
    }

    Candidate _candidates[MAX_CANDIDATES];
    size_t _count = 0;
};
