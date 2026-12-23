// The menu's open line to the NativeTM server (NativeTM --people). It runs as
// a process of its own for as long as the menu is open: the menu writes one
// request a line to it and reads what it prints, both split by tabs.
//
//   people                     person ... , people-end
//   find TEXT                  found ... , found-end TEXT
//   see NAME                   seen ..., row ..., seen-end NAME
//   tie ACTION NAME [TEXT]     add accept remove block unblock report
//   talk NAME                  line ID WHEN me|them TEXT (oldest first), talk-end NAME
//   say NAME TEXT
//   no NAME                    says no to NAME's invitation
//   picture NAME HASH          picture NAME HASH FILE: its frames (picture.h), kept in the
//                              folder pictures/ of --online-data; "-" when there is none
//   picture-try FILE           picture-tried FRAMES: how the file will look, before sending it
//   picture-set FILE           sending PERCENT ..., mine PERSON
//   picture-clear              mine PERSON
//
// Every request ends with done REQUEST or failed REQUEST WHY. In between it
// prints ready NAME (signed in; NAME is empty when not), offline, and
// event ACTION NAME [TEXT] as things happen.
#pragma once

int people_agent(int argc, char** argv);
