/*
 * MJ3 Evolution's Elo SmartSet touchscreen on the SC's first UART.
 * Packet format and commands follow Elo's SmartSet technical reference.
 */
#include "baseboard.h"

#include <pthread.h>
#include <string.h>

enum { PACKET_BYTES = 10, QUEUE_PACKETS = 32 };
enum { TOUCH_PRESS = 1, TOUCH_MOVE = 2, TOUCH_RELEASE = 4 };

static bool g_connected; /* selected by the core at cabinet startup */
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static struct {
    uint8_t command[PACKET_BYTES];
    unsigned command_len;
    uint8_t packets[QUEUE_PACKETS][PACKET_BYTES];
    unsigned head, pending, offset;
    uint8_t parameters[7];
    uint8_t mode[7];
    bool ready, down;
    uint16_t x, y;
} g_touch;

static uint8_t checksum(const uint8_t *packet)
{
    unsigned sum = 0xaa;
    for (unsigned i = 0; i < PACKET_BYTES - 1; i++) {
        sum += packet[i];
    }
    return (uint8_t)sum;
}

static void encode_packet(uint8_t packet[PACKET_BYTES], uint8_t type, const uint8_t data[7])
{
    packet[0] = 'U';
    packet[1] = type;
    memcpy(packet + 2, data, 7);
    packet[9] = checksum(packet);
}

static void queue_packet(uint8_t type, const uint8_t data[7])
{
    if (g_touch.pending == QUEUE_PACKETS) {
        return;
    }
    uint8_t *packet = g_touch.packets[(g_touch.head + g_touch.pending) % QUEUE_PACKETS];
    encode_packet(packet, type, data);
    g_touch.pending++;
}

static void reset(void)
{
    memset(&g_touch, 0, sizeof(g_touch));
    g_touch.parameters[0] = '0'; /* RS-232 */
    g_touch.parameters[1] = 5;   /* 9600 baud before the guest configures it */
    g_touch.mode[1] = 7;         /* initial, stream and release */
}

void chihiro_touch_init(bool connected)
{
    pthread_mutex_lock(&g_lock);
    reset();
    g_connected = connected;
    pthread_mutex_unlock(&g_lock);
}

bool chihiro_touch_connected(void)
{
    return g_connected;
}

void chihiro_touch_write(const uint8_t *bytes, unsigned count)
{
    pthread_mutex_lock(&g_lock);
    for (unsigned i = 0; i < count; i++) {
        if (!g_touch.command_len && bytes[i] != 'U') {
            continue;
        }
        uint8_t *command = g_touch.command;
        command[g_touch.command_len++] = bytes[i];
        if (g_touch.command_len != PACKET_BYTES) {
            continue;
        }
        g_touch.command_len = 0;
        if (command[9] != checksum(command)) {
            continue;
        }
        uint8_t ack[7] = {'0', '0', '0', '0'};
        switch (command[1]) {
        case 'R':
            reset();
            continue; /* cold reset has no acknowledgement */
        case 'P':
            memcpy(g_touch.parameters, command + 2, 7);
            break;
        case 'p':
            queue_packet('P', g_touch.parameters);
            g_touch.ready = true;
            break;
        case 'M':
            memcpy(g_touch.mode, command + 2, 7);
            break;
        case 'm':
            queue_packet('M', g_touch.mode);
            break;
        default:
            ack[0] = '1'; /* unrecognized command */
            break;
        }
        queue_packet('A', ack);
    }
    pthread_mutex_unlock(&g_lock);
}

unsigned chihiro_touch_read(uint8_t *bytes, unsigned count)
{
    pthread_mutex_lock(&g_lock);
    unsigned n = 0;
    while (n < count && g_touch.pending) {
        bytes[n++] = g_touch.packets[g_touch.head][g_touch.offset++];
        if (g_touch.offset == PACKET_BYTES) {
            g_touch.offset = 0;
            g_touch.head = (g_touch.head + 1) % QUEUE_PACKETS;
            g_touch.pending--;
        }
    }
    pthread_mutex_unlock(&g_lock);
    return n;
}

void nc_chihiro_board_touch(bool down, uint16_t x, uint16_t y)
{
    pthread_mutex_lock(&g_lock);
    if (g_connected && g_touch.ready && (down || g_touch.down)) {
        const uint8_t status = down ? (g_touch.down ? TOUCH_MOVE : TOUCH_PRESS) : TOUCH_RELEASE;
        const bool moved = x != g_touch.x || y != g_touch.y;
        if (down) {
            g_touch.x = x;
            g_touch.y = y;
        }
        if ((g_touch.mode[1] & status) && (status != TOUCH_MOVE || moved)) {
            uint8_t data[7] = {status, 0, 0, 0, 0, 0xff, 0};
            nc_wr16(data + 1, g_touch.x);
            nc_wr16(data + 3, g_touch.y);
            if (status == TOUCH_MOVE && g_touch.pending) {
                const unsigned last = (g_touch.head + g_touch.pending - 1) % QUEUE_PACKETS;
                uint8_t *packet = g_touch.packets[last];
                /* Keep only the newest consecutive motion until transmission has started. */
                if (packet[1] == 'T' && packet[2] == TOUCH_MOVE && (last != g_touch.head || !g_touch.offset)) {
                    encode_packet(packet, 'T', data);
                } else if (g_touch.pending < QUEUE_PACKETS - 1) {
                    queue_packet('T', data);
                }
            } else if (status != TOUCH_PRESS || g_touch.pending < QUEUE_PACKETS - 1) {
                queue_packet('T', data);
            } else {
                pthread_mutex_unlock(&g_lock);
                return;
            }
        }
        g_touch.down = down;
    }
    pthread_mutex_unlock(&g_lock);
}
