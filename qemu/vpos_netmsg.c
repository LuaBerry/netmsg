/* hw/misc/vpos_netmsg.c */
#include "qemu/osdep.h"
#include "hw/sysbus.h"
#include "qapi/error.h"
#include "qemu/module.h"
#include "qemu/cutils.h"

#include <sys/types.h>
#include <sys/socket.h>
#include <unistd.h>
#include <errno.h>
#include <netdb.h>
#include <string.h>
#include <stdio.h>

#define TYPE_VPOS_NETMSG "vpos-netmsg"
OBJECT_DECLARE_SIMPLE_TYPE(VPOSNetMsgState, VPOS_NETMSG)

/* Register map */
#define REG_CTRL        0x00
#define REG_STATUS      0x04
#define REG_ID          0x08
#define REG_CMD         0x0C
#define REG_DATA        0x10

/* CTRL bits (used by driver: bit 0, 1) */
#define CTRL_EN         (1u << 0)
#define CTRL_CLEAR      (1u << 1)

/* STATUS bits (used by driver: bit 1, 2, 3 -> remapped to bit 0, 1, 2) */
#define STATUS_BUSY     (1u << 0)
#define STATUS_RX_READY (1u << 1)
#define STATUS_ERROR    (1u << 2)

/* CMD bits/values (used by driver: bit 1, 2 -> remapped to bit 0, 1) */
#define CMD_POST        (1u << 0)
#define CMD_GET         (1u << 1)

#define MAX_TX_BUF      1024
#define MAX_RX_BUF      2048
#define MAX_HTTP_RESP   8192

/* External web server (plain HTTP) */
#define HTTP_HOST       "your-server.example.com"
#define HTTP_PORT       3000

/* Web API path */
#define HTTP_POST_PATH  "/es/messages"

typedef struct VPOSNetMsgState {
    SysBusDevice parent_obj;
    MemoryRegion mmio;

    uint32_t ctrl;
    uint32_t status;
    uint32_t id;
    uint32_t last_cmd;

    char tx_buf[MAX_TX_BUF];
    char rx_buf[MAX_RX_BUF];

    uint32_t tx_len;
    uint32_t rx_len;

    uint32_t tx_wpos;
    uint32_t rx_rpos;
} VPOSNetMsgState;

static void vpos_netmsg_set_error(VPOSNetMsgState *s)
{
    s->status &= ~STATUS_BUSY;
    s->status |= STATUS_ERROR;
}

static void vpos_netmsg_clear_runtime_status(VPOSNetMsgState *s)
{
    s->status &= ~(STATUS_BUSY | STATUS_ERROR | STATUS_RX_READY);
}

static void vpos_netmsg_set_rx_string(VPOSNetMsgState *s, const char *msg)
{
    pstrcpy(s->rx_buf, sizeof(s->rx_buf), msg);
    s->rx_len = strlen(s->rx_buf);
    s->rx_rpos = 0;

    if (s->rx_len > 0) {
        s->status |= STATUS_RX_READY;
    } else {
        s->status &= ~STATUS_RX_READY;
    }
}

static void vpos_netmsg_reset_buffers(VPOSNetMsgState *s)
{
    memset(s->tx_buf, 0, sizeof(s->tx_buf));
    memset(s->rx_buf, 0, sizeof(s->rx_buf));

    s->tx_len = 0;
    s->rx_len = 0;

    s->tx_wpos = 0;
    s->rx_rpos = 0;

    vpos_netmsg_clear_runtime_status(s);
}

static void vpos_netmsg_append_tx_char(VPOSNetMsgState *s, uint8_t ch)
{
    if (s->tx_wpos + 1 < MAX_TX_BUF) {
        s->tx_buf[s->tx_wpos++] = (char)ch;
        s->tx_buf[s->tx_wpos] = '\0';
        s->tx_len = s->tx_wpos;
    } else {
        vpos_netmsg_set_error(s);
    }
}

/* Resolve domain name and connect using TCP */
static int vpos_netmsg_connect_http_server(void)
{
    int fd = -1;
    int ret;
    char port_str[16];
    struct addrinfo hints;
    struct addrinfo *res = NULL;
    struct addrinfo *rp = NULL;

    snprintf(port_str, sizeof(port_str), "%d", HTTP_PORT);

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    ret = getaddrinfo(HTTP_HOST, port_str, &hints, &res);
    if (ret != 0) {
        return -1;
    }

    for (rp = res; rp != NULL; rp = rp->ai_next) {
        fd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (fd < 0) {
            continue;
        }

        if (connect(fd, rp->ai_addr, rp->ai_addrlen) == 0) {
            break;
        }

        close(fd);
        fd = -1;
    }

    freeaddrinfo(res);
    return fd;
}

static int vpos_netmsg_send_all(int fd, const char *buf, size_t len)
{
    size_t sent = 0;

    while (sent < len) {
        ssize_t n = send(fd, buf + sent, len - sent, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        sent += (size_t)n;
    }

    return 0;
}

static ssize_t vpos_netmsg_recv_all_into_buf(int fd, char *buf, size_t buf_sz)
{
    size_t total = 0;

    while (total + 1 < buf_sz) {
        ssize_t n = recv(fd, buf + total, buf_sz - 1 - total, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            break;
        }
        total += (size_t)n;
    }

    buf[total] = '\0';
    return (ssize_t)total;
}

static char *vpos_netmsg_find_body(char *resp)
{
    char *body = strstr(resp, "\r\n\r\n");
    if (!body) {
        return NULL;
    }
    return body + 4;
}

/* Escape only basic JSON chars */
static void vpos_netmsg_json_escape(const char *src, char *dst, size_t dst_sz)
{
    size_t i = 0, j = 0;

    while (src[i] != '\0' && j + 2 < dst_sz) {
        if (src[i] == '"' || src[i] == '\\') {
            dst[j++] = '\\';
            dst[j++] = src[i++];
        } else if ((unsigned char)src[i] >= 0x20) {
            dst[j++] = src[i++];
        } else {
            i++;
        }
    }

    dst[j] = '\0';
}

static int vpos_netmsg_http_post_message(VPOSNetMsgState *s)
{
    int fd = -1;
    char msg_esc[MAX_TX_BUF * 2];
    char body[4096];
    char req[8192];
    char resp[MAX_HTTP_RESP];
    ssize_t n;

    vpos_netmsg_json_escape(s->tx_buf, msg_esc, sizeof(msg_esc));

    snprintf(body, sizeof(body),
             "{\"id\":%u,\"message\":\"%s\"}",
             s->id, msg_esc);

    snprintf(req, sizeof(req),
             "POST " HTTP_POST_PATH " HTTP/1.1\r\n"
             "Host: " HTTP_HOST "\r\n"
             "Content-Type: application/json\r\n"
             "Content-Length: %zu\r\n"
             "Connection: close\r\n"
             "\r\n"
             "%s",
             strlen(body), body);

    fd = vpos_netmsg_connect_http_server();
    if (fd < 0) {
        return -1;
    }

    if (vpos_netmsg_send_all(fd, req, strlen(req)) < 0) {
        close(fd);
        return -1;
    }

    n = vpos_netmsg_recv_all_into_buf(fd, resp, sizeof(resp));
    close(fd);

    if (n <= 0) {
        return -1;
    }

    if (strstr(resp, "HTTP/1.1 200") || strstr(resp, "HTTP/1.1 201")) {
        return 0;
    }

    return -1;
}

static int vpos_netmsg_http_get_message(VPOSNetMsgState *s)
{
    int fd = -1;
    char req[1024];
    char resp[MAX_HTTP_RESP];
    ssize_t n;
    char *body;

    snprintf(req, sizeof(req),
             "GET " HTTP_POST_PATH "/%u HTTP/1.1\r\n"
             "Host: " HTTP_HOST "\r\n"
             "Connection: close\r\n"
             "\r\n",
             s->id);

    fd = vpos_netmsg_connect_http_server();
    if (fd < 0) {
        return -1;
    }

    if (vpos_netmsg_send_all(fd, req, strlen(req)) < 0) {
        close(fd);
        return -1;
    }

    n = vpos_netmsg_recv_all_into_buf(fd, resp, sizeof(resp));
    close(fd);

    if (n <= 0) {
        return -1;
    }

    if (!strstr(resp, "HTTP/1.1 200")) {
        return -1;
    }

    body = vpos_netmsg_find_body(resp);
    if (!body) {
        return -1;
    }

    vpos_netmsg_set_rx_string(s, body);
    return 0;
}

static void vpos_netmsg_execute_cmd(VPOSNetMsgState *s, uint32_t cmd)
{
    if (!(s->ctrl & CTRL_EN)) {
        vpos_netmsg_set_error(s);
        return;
    }

    s->status &= ~STATUS_ERROR;
    s->status |= STATUS_BUSY;
    s->last_cmd = cmd;

    switch (cmd) {
    case CMD_POST:
        if (vpos_netmsg_http_post_message(s) < 0) {
            vpos_netmsg_set_error(s);
            return;
        }
        s->status &= ~STATUS_BUSY;
        break;

    case CMD_GET:
        if (vpos_netmsg_http_get_message(s) < 0) {
            vpos_netmsg_set_error(s);
            return;
        }
        s->status &= ~STATUS_BUSY;
        break;

    default:
        s->status &= ~STATUS_BUSY;
        break;
    }
}

static uint64_t vpos_netmsg_read(void *opaque, hwaddr offset, unsigned size)
{
    VPOSNetMsgState *s = opaque;

    switch (offset) {
    case REG_CTRL:
        return s->ctrl;

    case REG_STATUS:
        return s->status & (STATUS_BUSY | STATUS_ERROR | STATUS_RX_READY);

    case REG_ID:
        return s->id;

    case REG_CMD:
        return s->last_cmd;

    case REG_DATA:
        if (s->rx_rpos < s->rx_len) {
            uint8_t ch = (uint8_t)s->rx_buf[s->rx_rpos++];
            if (s->rx_rpos >= s->rx_len) {
                s->status &= ~STATUS_RX_READY;
            }
            return (uint32_t)ch;
        }
        return 0;

    default:
        return 0;
    }
}

static void vpos_netmsg_write(void *opaque, hwaddr offset, uint64_t value,
                              unsigned size)
{
    VPOSNetMsgState *s = opaque;
    uint8_t ch = (uint8_t)(value & 0xff);

    switch (offset) {
    case REG_CTRL:
        s->ctrl = (uint32_t)value & (CTRL_EN | CTRL_CLEAR);
        if ((uint32_t)value & CTRL_CLEAR) {
            vpos_netmsg_reset_buffers(s);
        }
        break;

    case REG_ID:
        s->id = (uint32_t)value;
        break;

    case REG_CMD:
        vpos_netmsg_execute_cmd(s, (uint32_t)value);
        break;

    case REG_DATA:
        if (!(s->ctrl & CTRL_EN)) {
            vpos_netmsg_set_error(s);
            break;
        }
        vpos_netmsg_append_tx_char(s, ch);
        break;

    case REG_STATUS:
    default:
        break;
    }
}

static const MemoryRegionOps vpos_netmsg_ops = {
    .read = vpos_netmsg_read,
    .write = vpos_netmsg_write,
    .endianness = DEVICE_NATIVE_ENDIAN,
    .valid = {
        .min_access_size = 4,
        .max_access_size = 4,
    },
};

static void vpos_netmsg_init(Object *obj)
{
    VPOSNetMsgState *s = VPOS_NETMSG(obj);

    memory_region_init_io(&s->mmio, obj, &vpos_netmsg_ops, s,
                          TYPE_VPOS_NETMSG, 0x1000);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);

    s->ctrl = 0;
    s->status = 0;
    s->id = 0;
    s->last_cmd = 0;

    vpos_netmsg_reset_buffers(s);

    fprintf(stderr, "[VPOS-NETMSG] instance_init reached\n");
    fflush(stderr);
}

static const TypeInfo vpos_netmsg_info = {
    .name          = TYPE_VPOS_NETMSG,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(VPOSNetMsgState),
    .instance_init = vpos_netmsg_init,
};

static void vpos_netmsg_register_types(void)
{
    type_register_static(&vpos_netmsg_info);
}

type_init(vpos_netmsg_register_types)
