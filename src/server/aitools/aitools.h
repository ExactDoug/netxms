/*
** NetXMS - Network Management System
** Copyright (C) 2003-2026 Raden Solutions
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
** File: aitools.h
**
**/

#ifndef _aitools_h_
#define _aitools_h_

#include <nms_common.h>
#include <nms_util.h>
#include <nms_core.h>
#include <nxmodule.h>
#include <nxai.h>
#include <nxcore_logs.h>

#define DEBUG_TAG _T("ai.tools")

/**
 * Helpers shared across aitools translation units (defined in logs.cpp).
 */
const TCHAR *GetEventSeverityName(int severity);
void AddObjectAccessConstraint(StringBuffer& query, uint32_t userId, const TCHAR *objectIdColumn);

/**
 * Check if an optional object reference is given in tool arguments: the attribute is present, is not
 * JSON null and is not an empty string. Handlers use it to answer "Object not found" when such a
 * reference matches no object, instead of dropping the filter and answering for every object.
 */
static inline bool IsObjectReferenceGiven(json_t *arguments, const char *tag)
{
   json_t *value = json_object_get(arguments, tag);
   if ((value == nullptr) || json_is_null(value))
      return false;
   if (json_is_string(value))
   {
      const char *s = json_string_value(value);
      return (s != nullptr) && (s[0] != 0);
   }
   return true;
}

/**
 * Operational status: composite triage view (down nodes + grouped alarms + recent critical events).
 */
std::string F_OperationalStatus(json_t *arguments, uint32_t userId);

#endif
