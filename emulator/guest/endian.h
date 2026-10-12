#ifndef RV32_ENDIAN_H
#define RV32_ENDIAN_H

#define LITTLE_ENDIAN 1234
#define BIG_ENDIAN 4321
#define BYTE_ORDER LITTLE_ENDIAN

#define htobe16(value) __builtin_bswap16(value)
#define htole16(value) (value)
#define be16toh(value) __builtin_bswap16(value)
#define le16toh(value) (value)
#define htobe32(value) __builtin_bswap32(value)
#define htole32(value) (value)
#define be32toh(value) __builtin_bswap32(value)
#define le32toh(value) (value)

#endif
