/*
 * Host-test stubs for the integrated edge gateway.
 *
 * The end-to-end tests exercise the STUN core only and run on a plain
 * Ubuntu runner, where libuci and libjson-c development headers are not
 * available.  stunpunch.c still references these edge entry points, so
 * provide no-op implementations instead of linking the full edge stack.
 */

#include <stddef.h>

int stunpunch_edge_main(int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return 1;
}

void stunpunch_edge_request_stop(void)
{
}

void stunpunch_edge_request_reload(void)
{
}
