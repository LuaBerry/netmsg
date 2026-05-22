#include "vh_io_hal.h"
#include "netmsg.h"

#define NETMSG_TIMEOUT 10000000

// Wait until the device is no longer busy.
// Return -1 if a timeout or an error occurs.
static int vh_netmsg_wait_until_not_busy(void)
{
    unsigned int timeout = NETMSG_TIMEOUT;
    /* TODO:
     * Wait until the device is no longer busy.
     * Detect timeout by decrementing an integer.
     * Return -1 on timeout.
     */
    while(/* TODO */) {
        timeout--;
        /*if timeout, return -1*/
    }

    /* TODO:
     * If the device reports an error, return -1.
     */

    return 0;
}

// Write text to NETMSG_DATA.
static void vh_netmsg_write_text(const char *msg)
{
    int i = 0;

    while (msg[i] != '\0') {
        NETMSG_DATA = (unsigned int)msg[i];
        i++;
    }
}

// Read received text from NETMSG_DATA.
// Return the length of the received text.
static int vh_netmsg_read_text(char *out_buf, int out_buf_sz)
{
    int i = 0;

    if (out_buf_sz <= 0) {
        return -1;
    }

    // Read while the RX_READY.
    while (/* TODO */) {
        if (i >= out_buf_sz - 1) {
            break;
        }

        out_buf[i] = (char)(NETMSG_DATA & 0xFF);
        i++;
    }

    out_buf[i] = '\0';
    return i;
}

/*
 * Initialize the netmsg device.
 * This function enables the device and clears any previous state
 * before POST or GET operations are performed.
 */
void vh_netmsg_init(void)
{
    /* TODO:
     * Enable the device and clear its previous state.
     */
}

/*
 * Post a message to the lab server using the given ID.
 * This function prepares the device state, writes the ID and message,
 * triggers a POST request, and checks whether the operation succeeds.
 */
int vh_netmsg_post(unsigned int id, const char *msg)
{
    /* TODO:
     * 1. Enable/clear the device
     * 2. Write the ID
     * 3. Write the text data using vh_netmsg_write_text()
     * 4. Trigger the POST request
     * 5. Wait until the device is no longer busy
     * 6. Return -1 on timeout or error.
     */

    return 0;
}

/*
 * Retrieve a message from the lab server using the given ID.
 * This function sends a GET request, waits for the response,
 * reads the received text into out_buf, and returns its length.
 */
int vh_netmsg_get(unsigned int id, char *out_buf, int out_buf_sz)
{
    int len = 0;
    /* TODO:
     * 1. Enable/clear the device
     * 2. Write the ID
     * 3. Trigger the GET request
     * 4. Wait until the device is no longer busy
     * 5. Return -1 on timeout or error.
     * 6. Check whether RX data is ready
     * 7. Read the received text into out_buf using vh_netmsg_read_text()
     * 8. Return the text length.
     */

     return len;
}