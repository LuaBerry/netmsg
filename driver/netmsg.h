# ifndef NETMSG_H
# define NETMSG_H

void vh_netmsg_init(void);
int vh_netmsg_post(unsigned int id, const char *msg);
int vh_netmsg_get(unsigned int id, char *out_buf, int out_buf_sz);

# endif // NETMSG_H