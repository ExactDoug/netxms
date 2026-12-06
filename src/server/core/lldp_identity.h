/*
** NetXMS - Network Management System
** This file is distributed under the GNU General Public License, version 2
** or (at your option) any later version.
*/
#ifndef _lldp_identity_h_
#define _lldp_identity_h_

#include <nms_util.h>

/**
 * Decode LLDP networkAddress chassis ID: IANA family byte plus address bytes.
 */
static inline InetAddress DecodeLLDPNetworkAddress(const BYTE *id, size_t length)
{
   if ((id == nullptr) || (length == 0))
      return InetAddress();
   if ((id[0] == 1) && (length == 5))
      return InetAddress((static_cast<uint32_t>(id[1]) << 24) | (static_cast<uint32_t>(id[2]) << 16) |
                         (static_cast<uint32_t>(id[3]) << 8) | static_cast<uint32_t>(id[4]));
   if ((id[0] == 2) && (length == 17))
      return InetAddress(id + 1);
   return InetAddress();
}

/**
 * Decode a binary or textual MAC identifier without using it as an IP address.
 */
static inline MacAddress DecodeLLDPMacAddress(const BYTE *id, size_t length)
{
   if (id == nullptr)
      return MacAddress();
   MacAddress mac;
   if ((length == 6) || (length == 8))
   {
      mac = MacAddress(id, length);
   }
   else if ((length >= 12) && (length <= 23) && (memchr(id, 0, length) == nullptr))
   {
      char text[24];
      memcpy(text, id, length);
      text[length] = 0;
      mac = MacAddress::parse(text);
   }
   return (mac.isValid() && !mac.isBroadcast() && !mac.isMulticast()) ? mac : MacAddress();
}

#endif
