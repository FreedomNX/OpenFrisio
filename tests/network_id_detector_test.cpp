#include "Frisquet/NetworkIdDetector.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <vector>

using Bits = std::vector<bool>;
constexpr size_t CAPTURE = 80;

static void append(Bits& bits, const uint8_t* data, size_t length) {
    for (size_t i = 0; i < length * 8; ++i) bits.push_back(RadioCrc::getBit(data, i));
}

// Bits reçus à partir d'un point quelconque du préambule, suivis de bruit.
static void capture(uint8_t* out, size_t leadingBits, const uint8_t* id, uint8_t destination, uint8_t source, size_t length) {
    Bits bits;
    for (size_t i = 0; i < leadingBits; ++i) bits.push_back((leadingBits - i) % 2 == 0);
    append(bits, id, 4);
    uint8_t raw[RadioCrc::MAX_PAYLOAD + 3] = {uint8_t(length), destination, source, 0x04, 0x12, 0x01, 0x17};
    for (size_t i = 7; i <= length; ++i) raw[i] = rand();
    const uint16_t crc = RadioCrc::crc16(raw, length + 1);
    raw[length + 1] = crc >> 8;
    raw[length + 2] = crc;
    append(bits, raw, length + 3);
    while (bits.size() < CAPTURE * 8) bits.push_back(rand() & 1);
    memset(out, 0, CAPTURE);
    for (size_t i = 0; i < CAPTURE * 8; ++i) if (bits[i]) out[i / 8] |= 1U << (7 - i % 8);
}

int main() {
    srand(1);
    uint8_t raw[CAPTURE];
    NetworkIdDetector::Candidate found;

    const uint8_t boilers[] = {0x80, 0x83, 0x84};
    // Tout NetworkID, tout décalage et toute longueur, dans les deux sens.
    for (int i = 0; i < 20000; ++i) {
        const uint8_t id[4] = {uint8_t(rand()), uint8_t(rand()), uint8_t(rand()), uint8_t(rand())};
        const size_t lead = rand() % 41, length = 6 + rand() % 58;
        const uint8_t satellite = 0x08 + rand() % 3, boiler = boilers[rand() % 3];
        const bool request = rand() & 1;
        capture(raw, lead, id, request ? boiler : satellite, request ? satellite : boiler, length);
        assert(NetworkIdDetector::findFrame(raw, CAPTURE, found));
        assert(memcmp(found.id, id, 4) == 0 && found.satellite == satellite && found.boiler == boiler);
    }

    const uint8_t home[4] = {0xAA, 0x55, 0x12, 0x34}, neighbour[4] = {0x12, 0x34, 0x56, 0x78};
    const uint8_t broadcast[4] = {0xFF, 0xFF, 0xFF, 0xFF};

    // Trames corrompues, tronquées, d'association ou sans satellite : ignorées.
    capture(raw, 9, home, 0x80, 0x08, 23);
    raw[15] ^= 1;
    assert(!NetworkIdDetector::findFrame(raw, CAPTURE, found));
    capture(raw, 9, home, 0x80, 0x08, 23);
    for (size_t length = 0; length < 31; ++length) assert(!NetworkIdDetector::findFrame(raw, length, found));
    capture(raw, 9, broadcast, 0x08, 0x80, 11);
    assert(!NetworkIdDetector::findFrame(raw, CAPTURE, found));
    capture(raw, 9, home, 0x80, 0x7E, 23);
    assert(!NetworkIdDetector::findFrame(raw, CAPTURE, found));

    // Le même NetworkID doit être vu deux fois.
    NetworkIdDetector detector;
    capture(raw, 3, home, 0x80, 0x08, 23);
    assert(!detector.observe(raw, CAPTURE, -60));
    capture(raw, 14, neighbour, 0x80, 0x08, 23);
    assert(!detector.observe(raw, CAPTURE, -95));
    capture(raw, 22, home, 0x08, 0x80, 49);
    const NetworkIdDetector::Candidate* confirmed = detector.observe(raw, CAPTURE, -58);
    assert(confirmed && memcmp(confirmed->id, home, 4) == 0 && confirmed->sightings == 2);
    assert(detector.count() == 2);
    detector.reset();
    assert(detector.count() == 0);

    // Le bruit ne donne aucun candidat.
    for (int i = 0; i < 100000; ++i) {
        for (uint8_t& byte : raw) byte = rand();
        detector.observe(raw, CAPTURE, -110);
    }
    assert(detector.count() == 0);
    puts("OK : décalages, longueurs, corruption, broadcast, double observation et bruit");
}
