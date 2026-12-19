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
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
** GNU General Public License for more details.
**
** File: external_auth.h
**
**/

#ifndef _external_auth_h_
#define _external_auth_h_

#include <array>
#include <cstdint>
#include <ctime>
#include <map>
#include <string>
#include <utility>
#include <vector>

/**
 * UUID bytes (same canonical byte order as NetXMS uuid::getValue()).
 * Provider identifiers are allocated by trusted configuration, never chosen
 * by a provider response or derived from its display name.
 */
using ExternalAuthId = std::array<unsigned char, 16>;

/**
 * Provider-neutral validation result. Only a trusted server-side protocol
 * validator may produce VALIDATED. A result is not a NetXMS login or grant.
 */
enum class ExternalAuthValidation
{
   REJECTED,
   UNAVAILABLE,
   VALIDATED
};

struct ExternalAuthResult
{
   ExternalAuthValidation validation;
   std::string canonicalSubject;
   time_t authenticationTime;
   uint32_t assuranceFlags;

   ExternalAuthResult() : validation(ExternalAuthValidation::REJECTED), authenticationTime(0), assuranceFlags(0) { }
   ExternalAuthResult(ExternalAuthValidation v, const std::string& subject, time_t time, uint32_t assurance)
      : validation(v), canonicalSubject(subject), authenticationTime(time), assuranceFlags(assurance) { }
};

/**
 * Native account reference. Keep the GUID as well as the numeric ID: a
 * deleted user ID can be reused after a server restart.
 */
struct ExternalAuthAccount
{
   uint32_t userId;
   ExternalAuthId userGuid;

   ExternalAuthAccount() : userId(0), userGuid{} { }
   ExternalAuthAccount(uint32_t id, const ExternalAuthId& guid) : userId(id), userGuid(guid) { }
};

struct ExternalAuthProvider
{
   ExternalAuthId id;
   bool enabled;

   ExternalAuthProvider() : id{}, enabled(false) { }
   ExternalAuthProvider(const ExternalAuthId& id, bool enabled) : id(id), enabled(enabled) { }
};

struct ExternalIdentityBinding
{
   ExternalAuthId providerId;
   std::string canonicalSubject;
   ExternalAuthAccount account;

   ExternalIdentityBinding() : providerId{} { }
   ExternalIdentityBinding(const ExternalAuthId& provider, const std::string& subject, const ExternalAuthAccount& account)
      : providerId(provider), canonicalSubject(subject), account(account) { }
};

enum class ExternalIdentityStatus
{
   INVALID_CONFIGURATION,
   UNKNOWN_PROVIDER,
   DISABLED_PROVIDER,
   VALIDATION_FAILED,
   INVALID_SUBJECT,
   UNMAPPED,
   ACCOUNT_INELIGIBLE,
   MAPPED
};

/**
 * Immutable, exact mapping snapshot built from trusted administrator-managed
 * records. No username, email, case folding, trimming, normalization, or
 * claims-based role assignment. A malformed or ambiguous snapshot denies
 * every lookup rather than silently keeping the first or last binding.
 *
 * Concurrent readers may share a const snapshot. Future persistence/reload
 * must publish complete snapshots atomically and serialize revocation with
 * session issuance; an old snapshot is not proof of current authorization.
 */
class ExternalIdentityMap
{
private:
   using Key = std::pair<ExternalAuthId, std::string>;
   std::map<ExternalAuthId, bool> m_providers;
   std::map<Key, ExternalAuthAccount> m_bindings;
   bool m_valid;

   static bool validId(const ExternalAuthId& id)
   {
      return id != ExternalAuthId{};
   }

   static bool validSubject(const std::string& subject)
   {
      // Bound storage/input and reject embedded NULs before any C-string
      // boundary. Protocol-specific subject constraints belong to validators.
      return !subject.empty() && (subject.size() <= 1024) && (subject.find('\0') == std::string::npos);
   }

public:
   ExternalIdentityMap(const std::vector<ExternalAuthProvider>& providers, const std::vector<ExternalIdentityBinding>& bindings) : m_valid(false)
   {
      for(const auto& provider : providers)
      {
         if (!validId(provider.id) || !m_providers.emplace(provider.id, provider.enabled).second)
            return;
      }

      for(const auto& binding : bindings)
      {
         if ((m_providers.find(binding.providerId) == m_providers.end()) || !validSubject(binding.canonicalSubject) ||
             (binding.account.userId == 0) || !validId(binding.account.userGuid) ||
             !m_bindings.emplace(Key(binding.providerId, binding.canonicalSubject), binding.account).second)
            return;
      }
      m_valid = true;
   }

   ExternalIdentityMap& operator=(const ExternalIdentityMap&) = delete;

   bool isValid() const { return m_valid; }

   /**
    * Resolve a validated subject within the server-selected provider. MAPPED
    * means only that an explicit binding exists. Account/2FA/session policy
    * must still run; on every failure the output is cleared.
    */
   ExternalIdentityStatus resolve(const ExternalAuthId& providerId, const ExternalAuthResult& result, ExternalAuthAccount& account) const
   {
      account = ExternalAuthAccount{};
      if (!m_valid)
         return ExternalIdentityStatus::INVALID_CONFIGURATION;

      auto provider = m_providers.find(providerId);
      if (provider == m_providers.end())
         return ExternalIdentityStatus::UNKNOWN_PROVIDER;
      if (!provider->second)
         return ExternalIdentityStatus::DISABLED_PROVIDER;
      if (result.validation != ExternalAuthValidation::VALIDATED)
         return ExternalIdentityStatus::VALIDATION_FAILED;
      if (!validSubject(result.canonicalSubject))
         return ExternalIdentityStatus::INVALID_SUBJECT;

      auto binding = m_bindings.find(Key(providerId, result.canonicalSubject));
      if (binding == m_bindings.end())
         return ExternalIdentityStatus::UNMAPPED;
      account = binding->second;
      return ExternalIdentityStatus::MAPPED;
   }
};

#endif   /* _external_auth_h_ */
