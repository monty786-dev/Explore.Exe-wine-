/*
 * Explorer resource definitions
 *
 * Copyright 2011 Jay Yang
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#ifndef __WINE_EXPLORER_RESOURCE_H
#define __WINE_EXPLORER_RESOURCE_H

#define IDS_EXPLORER_TITLE 1
#define IDS_PATHBOX_LABEL 2
#define IDS_START_LABEL 3
#define IDS_RUN 4
#define IDS_EXIT_LABEL 5
#define IDS_EXIT_PROMPT 6
#define IDS_DESKTOP_TITLE 7
#define IDS_TASKBAR_SETTINGS_MENU 8
#define IDS_TASKBAR_SETTINGS_TITLE 9
#define IDS_FILE_EXPLORER_LABEL 10

/* taskbar settings dialog */
#define IDD_TASKBAR_SETTINGS      100

#define IDC_TASKBAR_HEIGHT        1001
#define IDC_TASKBAR_HEIGHT_SPIN   1002
#define IDC_AUTOHIDE_CHECK        1003
#define IDC_REVEAL_WIDTH          1004
#define IDC_REVEAL_WIDTH_SPIN     1005
#define IDC_REVEAL_ALIGN          1006
#define IDC_APPLY                 1007

/* taskbar context menu command */
#define ID_TASKBAR_SETTINGS_CMD   2001

#endif
