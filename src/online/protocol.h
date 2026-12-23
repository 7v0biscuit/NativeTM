/* What the launcher and nativetm-server say to each other.
   Message types (requests 1-0x3F, events 0x40-0x7E) and field tags. */
#ifndef NATIVETM_PROTOCOL_H
#define NATIVETM_PROTOCOL_H

#define ON_PROTOCOL_VERSION 1
#define ON_DEFAULT_PORT 47631
#define ON_PART_BYTES 1000 /* of a picture in one packet */
#define ON_WANT_MOST 128   /* parts asked for at once */

/* Requests. */
enum {
    ON_HELLO = 1,          /* -> season, ranked games, sign-in app ids */
    ON_SIGN_IN = 2,        /* provider, code[, name] -> token, profile */
    ON_PROFILE_GET = 3,    /* [name] -> profile */
    ON_PROFILE_SET = 4,    /* name, icon, colour, title -> profile */
    ON_SIGN_OUT = 5,
    ON_DELETE_ACCOUNT = 6,
    ON_QUEUE_JOIN = 7,     /* game, revision, version */
    ON_MATCH_RESULT = 8,   /* match, winner (1 or 2) */
    ON_LEADERBOARD = 9,    /* board, season, page -> rows */
    ON_QUEUE_LEAVE = 10,
    ON_AUTH = 11,          /* token: names this session's account */
    ON_WATCH = 12,         /* stay online in the menu: this session hears ON_EV_PEOPLE */
    ON_FIND = 13,          /* name (part of it) -> person rows */
    ON_PEOPLE = 14,        /* [more] -> person rows: requests, friends, people talked with, blocks */
    ON_TIE = 15,           /* name, action: add accept remove block unblock report[, text] -> person row */
    ON_TALK = 16,          /* name[, before] -> message rows, newest first */
    ON_SAY = 17,           /* name, text */
    ON_PICTURE_PUT = 18,   /* size, hash: then ON_RAW parts */
    ON_PICTURE_DONE = 19,  /* -> the parts still missing, or none: it is your picture now */
    ON_PICTURE_CLEAR = 20,
    ON_PICTURE_GET = 21,   /* name -> hash, size, kind: then ON_RAW wants */
    ON_INVITE = 22,        /* name, pool, build: invite them to a friendly match */
    ON_INVITE_ANSWER = 23, /* name, answer (1 yes, with pool and build; 0 no) */
    /* NativeTM's own accounts. The key is made from the password on the
       player's PC (src/online/password.h): the server never sees the password. */
    ON_SIGN_UP = 24,       /* name -> nothing if it is free; name, salt, key -> token, profile, recovery code */
    ON_NAME_SIGN_IN = 25,  /* name -> its salt; name, key -> token, profile */
    ON_RECOVER = 26        /* name, recovery code, salt, key -> token, profile, a new recovery code */
};

/* Events from the server. */
enum {
    ON_EV_LOBBY = 0x41,     /* players and seeds */
    ON_EV_MATCH = 0x42,     /* your next match: match id, opponent, your port */
    ON_EV_MATCH_END = 0x43, /* match id, winner, ratings */
    ON_EV_STANDINGS = 0x44, /* the lobby is over: places */
    ON_EV_ERROR = 0x45,     /* message */
    ON_EV_SEARCH = 0x47,    /* while queued: a row with the ratings being searched and how many are in range */
    ON_EV_PEOPLE = 0x46     /* action, name[, text]: message asked friend changed invite invite-over */
};

/* Field tags. */
enum {
    ON_F_ERROR = 1,     /* str: why a request was refused */
    ON_F_SEASON = 2,    /* u32 */
    ON_F_GAMES = 3,     /* str: comma-separated games open for ranked */
    ON_F_DISCORD = 4,   /* str: Discord app id */
    ON_F_GITHUB = 5,    /* str: GitHub app id */
    ON_F_VERSION = 6,   /* u32: protocol version */
    ON_F_PROVIDER = 7,  /* str: discord or github */
    ON_F_CODE = 8,      /* str: sign-in code */
    ON_F_NAME = 9,      /* str */
    ON_F_TOKEN = 10,    /* str */
    ON_F_ICON = 11,     /* u32 */
    ON_F_COLOUR = 12,   /* u32 */
    ON_F_TITLE = 13,    /* u32 */
    ON_F_LEVEL = 14,    /* u32 */
    ON_F_XP = 15,       /* u32 */
    ON_F_GAME = 16,     /* str */
    ON_F_REVISION = 17, /* str */
    ON_F_RATING = 18,   /* u32 */
    ON_F_TIER = 19,     /* str */
    ON_F_MATCH = 20,    /* u32 */
    ON_F_WINNER = 21,   /* u32: 1 or 2 */
    ON_F_PORT = 22,     /* u32: 1 = controller 1 */
    ON_F_BOARD = 23,    /* str: ranked, ranked:<game> (older seasons) or level */
    ON_F_PAGE = 24,     /* u32 */
    ON_F_ROW = 25,      /* str, repeated: one leaderboard or profile line */
    ON_F_OPPONENT = 26, /* str: name */
    ON_F_PLACE = 27,    /* u32 */
    ON_F_REDIRECT = 28, /* str: the sign-in callback address */
    ON_F_DATA = 29,       /* bytes: relayed lockstep packet */
    ON_F_DISCORD_AUTH = 30, /* str: where Discord's sign-in page is */
    ON_F_GITHUB_AUTH = 31,  /* str: where GitHub's sign-in page is */
    ON_F_NEED_NAME = 32,    /* u32 1: a new account; send ON_SIGN_IN again with a name */
    ON_F_ATTEMPT = 33,      /* u32: 1, or 2 for a match replayed after the results disagreed */
    ON_F_ROUND = 34,        /* u32: bracket round, from 1 */
    ON_F_BUILD = 35,        /* str: the NativeTM version (dev for builds from source) */
    ON_F_POOL = 36,         /* str: the games a player can be drawn into: "id disc levels;..." */
    ON_F_LEVEL_DRAWN = 37,  /* u32: the match's level, from 0 (ON_F_GAME is its game) */
    ON_F_PERSON = 38,       /* str, repeated: a player, tab-separated (tools/server/people.cpp);
                               in a request, u32 1: send it */
    ON_F_ACTION = 39,       /* str */
    ON_F_TEXT = 40,         /* str */
    ON_F_MORE = 41,         /* u32: there is more; send this back to get it */
    ON_F_BEFORE = 42,       /* u32: messages older than this one */
    ON_F_SIZE = 43,         /* u32: bytes */
    ON_F_HASH = 44,         /* str */
    ON_F_KIND = 45,         /* str: png, jpg or gif */
    ON_F_PART = 46,         /* bytes: u16 part number, then up to ON_PART_BYTES of the picture */
    ON_F_WANT = 47,         /* bytes: u16 part numbers */
    ON_F_ANSWER = 48,       /* u32 */
    ON_F_PICTURE_LIMIT = 49, /* u32: the largest picture the server takes, in bytes */
    ON_F_SALT = 50,         /* bytes: 16 */
    ON_F_KEY = 51,          /* bytes: 32 */
    ON_F_RECOVERY = 52,     /* str: gets an account back when its password is lost */
    ON_F_SIGN_UP = 53       /* u32 1: new accounts with a name and a password can be made */
};

#endif
