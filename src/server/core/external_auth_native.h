/*
** NetXMS - Network Management System
**
** This program is free software; you can redistribute it and/or modify
** it under the terms of the GNU General Public License as published by
** the Free Software Foundation; either version 2 of the License, or
** (at your option) any later version.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
** You should have received a copy of the GNU General Public License
** along with this program; if not, write to the Free Software
** Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
**
** File: external_auth_native.h
**
**/

#ifndef _external_auth_native_h_
#define _external_auth_native_h_

#include "nxcore.h"
#include <nms_users.h>
#include "external_auth.h"

/**
 * Resolve an incoming, validated external identity to an eligible native
 * account without performing authentication or issuing credentials. This is
 * still a point-in-time check: the WebAPI login completion path must recheck
 * current mapping and native state before and after any required 2FA.
 */
static inline ExternalIdentityStatus ResolveExternalAuthAccount(const ExternalIdentityMap& identities,
      const ExternalAuthId& providerId, const ExternalAuthResult& result, ExternalAuthAccount& account)
{
   ExternalIdentityStatus status = identities.resolve(providerId, result, account);
   if (status != ExternalIdentityStatus::MAPPED)
      return status;

   if (!ValidateExternalAuthAccount(account.userId, uuid(account.userGuid.data())))
   {
      account = ExternalAuthAccount{};
      return ExternalIdentityStatus::ACCOUNT_INELIGIBLE;
   }
   return ExternalIdentityStatus::MAPPED;
}

#endif   /* _external_auth_native_h_ */
