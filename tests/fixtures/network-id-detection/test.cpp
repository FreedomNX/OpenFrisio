#include "radio-fixture.h"
#include "Frisquet/BoilerIdentity.h"
#include "Frisquet/NetworkIdDetector.h"

void delay(uint32_t ms) { clockMs += ms; }
void error(const char *, ...) {}

struct Config {
    NetworkID network{{1, 2, 3, 4}};
    NetworkID getNetworkID() { return network; }
};
struct FrisquetManager {
    FrisquetRadio _radio;
    Config _cfg;
    enum class Detection : uint8_t { Idle, Listening, Found, TimedOut };
    static constexpr uint32_t DETECTION_TIMEOUT_MS = 30UL * 60 * 1000;
    NetworkIdDetector _networkIdDetector;
    Detection _detection = Detection::Idle;
    uint32_t _detectionStartedMs = 0;
    uint32_t detectionElapsedMs() const { return millis() - _detectionStartedMs; }
    int16_t startDetection();
    void stopDetection();
    void endDetection(Detection);
    void pollDetection();
};
#include "detection-methods.inc"
using Detection = FrisquetManager::Detection;

// Trame du satellite Z1 vers la chaudière, NetworkID AA:BB:CC:DD.
Radio::Packet request() {
    Radio::Packet packet{std::vector<byte>(Radio::CAPTURE_LENGTH), 0};
    const byte frame[] = {0xAA, 0xBB, 0xCC, 0xDD, 10, 0x80, 0x08, 4, 8, 1, 3, 0xA0, 0x29, 0, 0x15};
    memcpy(packet.data.data(), frame, sizeof(frame));
    const uint16_t crc = RadioCrc::crc16(frame + 4, 11);
    packet.data[15] = crc >> 8;
    packet.data[16] = crc;
    return packet;
}

void assertSilent(FrisquetRadio &radio) {
    byte data[16] = {};
    size_t length = sizeof(data);
    assert(radio.busy() && radio.detecting());
    assert(radio.transmit(data, sizeof(data)) == FrisquetRadio::ERR_BUSY);
    assert(radio.sendAsk(8, 0x80, 4, 8, 1, 0xA029, 1, data, length) == FrisquetRadio::ERR_BUSY);
    assert(radio.sendAnswer(8, 0x80, 4, 8, 1, 3, data, 2) == FrisquetRadio::ERR_BUSY);
    assert(!radio.beginRead(0x7E, {}, 0xA029, 1) && radio.sent.empty());
}

int main() {
    {
        FrisquetManager manager;
        assert(manager.startDetection() == 0 && manager._radio.capturing);
        assertSilent(manager._radio);
        // Une deuxième demande ne perd pas l'écoute en cours.
        assert(manager.startDetection() == 0 && manager._radio.captures == 1);
        manager._radio.packets.push_back(request());
        manager.pollDetection();
        assert(manager._detection == Detection::Listening && manager._networkIdDetector.count() == 1);
        assert(manager._radio.capturing);
        assertSilent(manager._radio);
        manager._radio.packets.push_back(request());
        const unsigned rearms = manager._radio.rearms, syncChanges = manager._radio.syncChanges;
        manager.pollDetection();
        const byte expected[] = {0xAA, 0xBB, 0xCC, 0xDD};
        assert(manager._detection == Detection::Found);
        assert(!memcmp(manager._networkIdDetector.candidate(0).id, expected, 4));
        // Réseau configuré et écoute normale rétablis, configuration inchangée.
        assert(manager._radio.syncChanges == syncChanges + 1 && manager._radio.rearms > rearms);
        assert(!manager._radio.busy() && manager._cfg.network.bytes[0] == 1 && manager._radio.sent.empty());
    }
    {
        FrisquetManager manager;
        assert(manager.startDetection() == 0);
        clockMs += FrisquetManager::DETECTION_TIMEOUT_MS - 1;
        manager.pollDetection();
        assert(manager._detection == Detection::Listening);
        ++clockMs;
        manager.pollDetection();
        assert(manager._detection == Detection::TimedOut && !manager._radio.busy());
    }
    {
        // Une mise à jour commencée pendant l'écoute garde la radio suspendue.
        FrisquetManager manager;
        assert(manager.startDetection() == 0);
        manager._radio.suspend(FrisquetRadio::Pause::HttpOta, true);
        manager.stopDetection();
        assert(manager._detection == Detection::Idle && manager._radio.busy());
        assert(manager.startDetection() == FrisquetRadio::ERR_BUSY);
        manager._radio.suspend(FrisquetRadio::Pause::HttpOta, false);
        assert(!manager._radio.busy());
    }
    {
        // Carte sans capture brute (SX1276) : échec signalé, radio libérée.
        FrisquetManager manager;
        manager._radio.rearmResult = -1;
        assert(manager.startDetection() == -1);
        assert(manager._detection == Detection::Idle && !manager._radio.busy());
    }
    {
        // Réarmement impossible en cours d'écoute : ne pas rester sourd 30 minutes.
        FrisquetManager manager;
        assert(manager.startDetection() == 0);
        manager._radio.packets.push_back(request());
        manager._radio.rearmResult = -1;
        manager.pollDetection();
        assert(manager._detection == Detection::Idle && !manager._radio.busy());
    }
    puts("OK : écoute sans émission, confirmation, délai, mise à jour concurrente et carte non prise en charge");
}
