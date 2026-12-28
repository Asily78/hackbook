// SPDX-License-Identifier: GPL-3.0-or-later
// The finger reader, as service.cpp needs it. reader.cpp speaks to the driver of the Secure Enclave, fake.cpp is for the virtual machine
#pragma once
#include <cstdint>
#include <vector>
#include <linux/types.h>
#include "apple-sep.h"

struct Finger { __u8 uuid[SEP_BIO_UUID_LEN]; int id, user; };

namespace reader {
bool open();	// Takes a while. false: not in this start
bool ready();
bool fingers(std::vector<Finger> &);	// false: not known now, which is not the same as none
int room();	// How many the enclave holds
int enrol(int user, int id);	// 0 or an errno
bool enrolling(sep_bio_enrol_poll &);
int verify();
bool verifying(sep_bio_verify_poll &);
void cancel();
bool remove(const Finger &);
bool rearm();	// After a password that Android has checked
int news();	// A file to poll
}
void say(const char *form, ...) __attribute__((format(printf, 1, 2)));
