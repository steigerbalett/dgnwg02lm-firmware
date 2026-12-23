#pragma once
struct hostent { char **h_addr_list; };
struct hostent *lwip_gethostbyname(const char *n);
