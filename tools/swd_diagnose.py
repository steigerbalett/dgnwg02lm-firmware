#!/usr/bin/env python3
"""
Zeigt per SWD, wo die Firmware haengt (ST-Link + OpenOCD), Xiaomi Gateway 2.

    py swd_diagnose.py

Schreibt nichts in den Flash. So geht es: Gateway einschalten, warten, bis der Fehler da ist,
dann bei laufendem Strom den ST-Link anschliessen und das Skript starten. Ohne Strom
dazwischen, sonst ist der Zustand weg.

Das Ergebnis steht in diagnose.txt: IP-Adresse, Zaehler, Namen der Aufgaben und Adressen im
Programm. Danach steht der Chip still, bis der Strom kurz getrennt wird.
Der ausgelesene Speicher enthaelt WLAN-Daten. Er bleibt auf diesem PC und wird am Ende
geloescht. Braucht swd_basis.py im selben Ordner.
"""
import hashlib
import os
import struct
import sys

import swd_basis
from swd_basis import Stop, openocd, take

RAM, RAM_LEN = 0x20000000, 0x20000
CODE, CODE_LEN = 0x100000, 0x60000
NV, NV_LEN = 0x480C0000, 0x1000             # bleibt bei einem Neustart erhalten
LOG, LOG_SIZE = 0x800, 2032                 # die letzten Ausgaben, mw320/src/log.c

# Adressen aus der fertigen Firmware. Fuer selbst gebaute gibt es den Eintrag mit
# python3 mw320/tests/test_diagnose.py <dgw.axf> "<Version>"
BUILDS = {
    '0.9.14': ('25bfb81c9c2f84fafee9344288b69e7270fb170ed780e436a600b6c7f1da50e7', 0x24d8, {
        'pxReadyTasksLists': 0x2000d56c, 'xDelayedTaskList1': 0x2000d558, 'xDelayedTaskList2': 0x2000d544, 'xPendingReadyList': 0x2000d528, 'xSuspendedTaskList': 0x2000d4fc, 'pxCurrentTCB': 0x2000d5f8, 'last': 0x2000741c, 'xTickCount': 0x2000d4f4, 'uxCurrentNumberOfTasks': 0x2000d4f8, 'uxSchedulerSuspended': 0x2000d4d0, 'uxCriticalNesting': 0x20000a1c, 'setup_mode': 0x20005070, 'wifi_up': 0x2000506c, 'link_up': 0x20000e24, 'status_mode': 0x20004f2c, 'dev_ip': 0x20009010, 'dev_id': 0x20000978, 'heap_low': 0x20000e20, 'seen': 0x20000e28, 'crash': 0x480c0044, 'von': 0x1f0025a0, 'bis': 0x1f08e138, 'neu': 1}),
    '0.9.12 oder 0.9.13': ('847b5ac201e95b4f9030c9c860ca4427183f34ca91913411770c35d1b9c5904b', 0x24d8, {
        'pxReadyTasksLists': 0x2000d56c, 'xDelayedTaskList1': 0x2000d558, 'xDelayedTaskList2': 0x2000d544, 'xPendingReadyList': 0x2000d528, 'xSuspendedTaskList': 0x2000d4fc, 'pxCurrentTCB': 0x2000d5f8, 'last': 0x2000741c, 'xTickCount': 0x2000d4f4, 'uxCurrentNumberOfTasks': 0x2000d4f8, 'uxSchedulerSuspended': 0x2000d4d0, 'uxCriticalNesting': 0x20000a1c, 'setup_mode': 0x20005070, 'wifi_up': 0x2000506c, 'link_up': 0x20000e24, 'status_mode': 0x20004f2c, 'dev_ip': 0x20009010, 'dev_id': 0x20000978, 'heap_low': 0x20000e20, 'seen': 0x20000e28, 'crash': 0x480c0044, 'von': 0x1f0025a0, 'bis': 0x1f08e088, 'neu': 1}),
    '0.9.11': ('7daa08d4381f94f9b45b979c06c6613de9c5d394e44bce6e5027e83f7f0678de', 0x24d8, {
        'pxReadyTasksLists': 0x2000d558, 'xDelayedTaskList1': 0x2000d544, 'xDelayedTaskList2': 0x2000d530, 'xPendingReadyList': 0x2000d514, 'xSuspendedTaskList': 0x2000d4e8, 'pxCurrentTCB': 0x2000d5e4, 'last': 0x20007408, 'xTickCount': 0x2000d4e0, 'uxCurrentNumberOfTasks': 0x2000d4e4, 'uxSchedulerSuspended': 0x2000d4bc, 'uxCriticalNesting': 0x20000a1c, 'setup_mode': 0x2000505c, 'wifi_up': 0x20005058, 'link_up': 0x20000e24, 'status_mode': 0x20004f18, 'dev_ip': 0x20008ffc, 'dev_id': 0x20000978, 'heap_low': 0x20000e20, 'seen': 0x20000e28, 'crash': 0x480c0044, 'von': 0x1f0025a0, 'bis': 0x1f08dd08, 'neu': 1}),
    '0.9.10': ('371c1f54e0c66a1e4332908b0668bf2424b2a1d3a9550cedfe0e6ef1df6ca4f2', 0x24d8, {
        'pxReadyTasksLists': 0x2000d558, 'xDelayedTaskList1': 0x2000d544, 'xDelayedTaskList2': 0x2000d530, 'xPendingReadyList': 0x2000d514, 'xSuspendedTaskList': 0x2000d4e8, 'pxCurrentTCB': 0x2000d5e4, 'last': 0x20007408, 'xTickCount': 0x2000d4e0, 'uxCurrentNumberOfTasks': 0x2000d4e4, 'uxSchedulerSuspended': 0x2000d4bc, 'uxCriticalNesting': 0x20000a1c, 'setup_mode': 0x2000505c, 'wifi_up': 0x20005058, 'link_up': 0x20000e24, 'status_mode': 0x20004f18, 'dev_ip': 0x20008ffc, 'dev_id': 0x20000978, 'heap_low': 0x20000e20, 'seen': 0x20000e28, 'crash': 0x480c0044, 'von': 0x1f0025a0, 'bis': 0x1f08dca8, 'neu': 1}),
    '0.9.10 bis 0.9.14 initial': ('a45dd5037977e6a67b18871aa1e87627ce8c93010ae02d5850909e3f4e6a812e', 0x23a8, {
        'pxReadyTasksLists': 0x20004e4c, 'xDelayedTaskList1': 0x20004e38, 'xDelayedTaskList2': 0x20004e24, 'xPendingReadyList': 0x20004e08, 'xSuspendedTaskList': 0x20004ddc, 'pxCurrentTCB': 0x20004ed8, 'last': 0x20002cec, 'xTickCount': 0x20004dd4, 'uxCurrentNumberOfTasks': 0x20004dd8, 'uxSchedulerSuspended': 0x20004db0, 'uxCriticalNesting': 0x200007d0, 'setup_mode': 0x20000bd4, 'wifi_up': 0x20000bd0, 'link_up': 0x20002d0c, 'status_mode': 0x20000c94, 'dev_ip': 0x20003280, 'dev_id': 0x2000072c, 'heap_low': 0x20002d08, 'seen': 0x20002d10, 'crash': 0x480c0044, 'von': 0x1f002470, 'bis': 0x1f0629a8, 'neu': 1}),
    '0.9.9': ('6f9b40358dceac1c0598871c5c83630f2edd1ff8439a3bd177f52d77bc2177e0', 0x24d8, {
        'pxReadyTasksLists': 0x2000d558, 'xDelayedTaskList1': 0x2000d544, 'xDelayedTaskList2': 0x2000d530, 'xPendingReadyList': 0x2000d514, 'xSuspendedTaskList': 0x2000d4e8, 'pxCurrentTCB': 0x2000d5e4, 'last': 0x20007408, 'xTickCount': 0x2000d4e0, 'uxCurrentNumberOfTasks': 0x2000d4e4, 'uxSchedulerSuspended': 0x2000d4bc, 'uxCriticalNesting': 0x20000a1c, 'setup_mode': 0x2000505c, 'wifi_up': 0x20005058, 'link_up': 0x20000e24, 'status_mode': 0x20004f18, 'dev_ip': 0x20008ffc, 'dev_id': 0x20000978, 'heap_low': 0x20000e20, 'seen': 0x20000e28, 'crash': 0x480c0044, 'von': 0x1f0025a0, 'bis': 0x1f08db98, 'neu': 1}),
    '0.9.9 initial': ('e875b9096e6b7d1708939f29d367ae75303f8b7af7c1c0fb2569b6521e89f102', 0x23a8, {
        'pxReadyTasksLists': 0x20004e4c, 'xDelayedTaskList1': 0x20004e38, 'xDelayedTaskList2': 0x20004e24, 'xPendingReadyList': 0x20004e08, 'xSuspendedTaskList': 0x20004ddc, 'pxCurrentTCB': 0x20004ed8, 'last': 0x20002cec, 'xTickCount': 0x20004dd4, 'uxCurrentNumberOfTasks': 0x20004dd8, 'uxSchedulerSuspended': 0x20004db0, 'uxCriticalNesting': 0x200007d0, 'setup_mode': 0x20000bd4, 'wifi_up': 0x20000bd0, 'link_up': 0x20002d0c, 'status_mode': 0x20000c94, 'dev_ip': 0x20003280, 'dev_id': 0x2000072c, 'heap_low': 0x20002d08, 'seen': 0x20002d10, 'crash': 0x480c0044, 'von': 0x1f002470, 'bis': 0x1f0628a8, 'neu': 1}),
    '0.9.8': ('04491e579f3d9f699d3923287f2724e702b449baebb66ab8c62b0c927d539aae', 0x24d8, {
        'pxReadyTasksLists': 0x2000d554, 'xDelayedTaskList1': 0x2000d540, 'xDelayedTaskList2': 0x2000d52c, 'xPendingReadyList': 0x2000d510, 'xSuspendedTaskList': 0x2000d4e4, 'pxCurrentTCB': 0x2000d5e0, 'last': 0x20007404, 'xTickCount': 0x2000d4dc, 'uxCurrentNumberOfTasks': 0x2000d4e0, 'uxSchedulerSuspended': 0x2000d4b8, 'uxCriticalNesting': 0x20000a1c, 'setup_mode': 0x20005058, 'wifi_up': 0x20005054, 'link_up': 0x20000e24, 'status_mode': 0x20004f14, 'dev_ip': 0x20008ff8, 'dev_id': 0x20000978, 'heap_low': 0x20000e20, 'seen': 0x20000e28, 'crash': 0x480c0044, 'von': 0x1f0025a0, 'bis': 0x1f08d518, 'neu': 1}),
    '0.9.7': ('7d4ed4ec04f8fd433dee30a99215a32bb64fd183f678b016727be08c59f1efcf', 0x24d8, {
        'pxReadyTasksLists': 0x2000d554, 'xDelayedTaskList1': 0x2000d540, 'xDelayedTaskList2': 0x2000d52c, 'xPendingReadyList': 0x2000d510, 'xSuspendedTaskList': 0x2000d4e4, 'pxCurrentTCB': 0x2000d5e0, 'last': 0x20007404, 'xTickCount': 0x2000d4dc, 'uxCurrentNumberOfTasks': 0x2000d4e0, 'uxSchedulerSuspended': 0x2000d4b8, 'uxCriticalNesting': 0x20000a1c, 'setup_mode': 0x20005058, 'wifi_up': 0x20005054, 'link_up': 0x20000e24, 'status_mode': 0x20004f14, 'dev_ip': 0x20008ff8, 'dev_id': 0x20000978, 'heap_low': 0x20000e20, 'seen': 0x20000e28, 'crash': 0x480c0044, 'von': 0x1f0025a0, 'bis': 0x1f08d498, 'neu': 1}),
    '0.9.7 oder 0.9.8 initial': ('c24503fba621ef7fbcb539b1da678df52ed837f302a2bdd105ec1daae4a015f9', 0x23a8, {
        'pxReadyTasksLists': 0x20004e4c, 'xDelayedTaskList1': 0x20004e38, 'xDelayedTaskList2': 0x20004e24, 'xPendingReadyList': 0x20004e08, 'xSuspendedTaskList': 0x20004ddc, 'pxCurrentTCB': 0x20004ed8, 'last': 0x20002cec, 'xTickCount': 0x20004dd4, 'uxCurrentNumberOfTasks': 0x20004dd8, 'uxSchedulerSuspended': 0x20004db0, 'uxCriticalNesting': 0x200007d0, 'setup_mode': 0x20000bd4, 'wifi_up': 0x20000bd0, 'link_up': 0x20002d0c, 'status_mode': 0x20000c94, 'dev_ip': 0x20003280, 'dev_id': 0x2000072c, 'heap_low': 0x20002d08, 'seen': 0x20002d10, 'crash': 0x480c0044, 'von': 0x1f002470, 'bis': 0x1f0628a8, 'neu': 1}),
    '0.9.6': ('33af10874fb19a6d06622b32619920bf8562e2c1b6db418856ec8bd2ed9e592a', 0x24d8, {
        'pxReadyTasksLists': 0x2000d5b8, 'xDelayedTaskList1': 0x2000d5a4, 'xDelayedTaskList2': 0x2000d590, 'xPendingReadyList': 0x2000d574, 'xSuspendedTaskList': 0x2000d548, 'pxCurrentTCB': 0x2000d644, 'last': 0x200073fc, 'xTickCount': 0x2000d540, 'uxCurrentNumberOfTasks': 0x2000d544, 'uxSchedulerSuspended': 0x2000d51c, 'uxCriticalNesting': 0x20000a18, 'setup_mode': 0x20005050, 'wifi_up': 0x2000504c, 'link_up': 0x20000e1c, 'status_mode': 0x20004f0c, 'dev_ip': 0x20008fdc, 'dev_id': 0x20000974, 'heap_low': 0x20000e18, 'seen': 0x20000e20, 'crash': 0x480c0044, 'von': 0x1f0025a0, 'bis': 0x1f08d7c8, 'neu': 1}),
    '0.9.6 initial': ('8fd591860b5ec12242f1d87497a181ea7ea05c2e7b8478ebd3efbc8803473f63', 0x23a8, {
        'pxReadyTasksLists': 0x20004e4c, 'xDelayedTaskList1': 0x20004e38, 'xDelayedTaskList2': 0x20004e24, 'xPendingReadyList': 0x20004e08, 'xSuspendedTaskList': 0x20004ddc, 'pxCurrentTCB': 0x20004ed8, 'last': 0x20002cec, 'xTickCount': 0x20004dd4, 'uxCurrentNumberOfTasks': 0x20004dd8, 'uxSchedulerSuspended': 0x20004db0, 'uxCriticalNesting': 0x200007d0, 'setup_mode': 0x20000bd4, 'wifi_up': 0x20000bd0, 'link_up': 0x20002d0c, 'status_mode': 0x20000c94, 'dev_ip': 0x20003280, 'dev_id': 0x2000072c, 'heap_low': 0x20002d08, 'seen': 0x20002d10, 'crash': 0x480c0044, 'von': 0x1f002470, 'bis': 0x1f0628b8, 'neu': 1}),
    '0.9.5': ('c4a2b6147f9a91cf3a6a888923f07207f42d0badec187ffac800a2a1ec640bc5', 0x24d8, {
        'pxReadyTasksLists': 0x2000d550, 'xDelayedTaskList1': 0x2000d53c, 'xDelayedTaskList2': 0x2000d528, 'xPendingReadyList': 0x2000d50c, 'xSuspendedTaskList': 0x2000d4e0, 'pxCurrentTCB': 0x2000d5dc, 'last': 0x20007394, 'xTickCount': 0x2000d4d8, 'uxCurrentNumberOfTasks': 0x2000d4dc, 'uxSchedulerSuspended': 0x2000d4b4, 'uxCriticalNesting': 0x20000a18, 'setup_mode': 0x2000504c, 'wifi_up': 0x20005048, 'link_up': 0x20000e1c, 'status_mode': 0x20004f08, 'dev_ip': 0x20008f74, 'dev_id': 0x20000974, 'heap_low': 0x20000e18, 'seen': 0x20000e20, 'crash': 0x480c0044, 'von': 0x1f0025a0, 'bis': 0x1f08ce28, 'neu': 1}),
    '0.9.3 bis 0.9.5 initial': ('564694f73fe75b7fe3d7945480c7ac17d3cdd90ac61c588376bf6a0b91acf022', 0x23a8, {
        'pxReadyTasksLists': 0x20004e4c, 'xDelayedTaskList1': 0x20004e38, 'xDelayedTaskList2': 0x20004e24, 'xPendingReadyList': 0x20004e08, 'xSuspendedTaskList': 0x20004ddc, 'pxCurrentTCB': 0x20004ed8, 'last': 0x20002cec, 'xTickCount': 0x20004dd4, 'uxCurrentNumberOfTasks': 0x20004dd8, 'uxSchedulerSuspended': 0x20004db0, 'uxCriticalNesting': 0x200007d0, 'setup_mode': 0x20000bd4, 'wifi_up': 0x20000bd0, 'link_up': 0x20002d0c, 'status_mode': 0x20000c94, 'dev_ip': 0x20003280, 'dev_id': 0x2000072c, 'heap_low': 0x20002d08, 'seen': 0x20002d10, 'crash': 0x480c0044, 'von': 0x1f002470, 'bis': 0x1f062868, 'neu': 1}),
    '0.9.4': ('0269d268cba6ec5c0801eed033a6921694db17569a0a2f850d6dbff959cbd059', 0x24d8, {
        'pxReadyTasksLists': 0x2000d314, 'xDelayedTaskList1': 0x2000d300, 'xDelayedTaskList2': 0x2000d2ec, 'xPendingReadyList': 0x2000d2d0, 'xSuspendedTaskList': 0x2000d2a4, 'pxCurrentTCB': 0x2000d3a0, 'last': 0x20007380, 'xTickCount': 0x2000d29c, 'uxCurrentNumberOfTasks': 0x2000d2a0, 'uxSchedulerSuspended': 0x2000d278, 'uxCriticalNesting': 0x20000a18, 'setup_mode': 0x20005038, 'wifi_up': 0x20005034, 'link_up': 0x20000e1c, 'status_mode': 0x20004ef4, 'dev_ip': 0x20008d38, 'dev_id': 0x20000974, 'heap_low': 0x20000e18, 'seen': 0x20000e20, 'crash': 0x480c0044, 'von': 0x1f0025a0, 'bis': 0x1f08ca68, 'neu': 1}),
    '0.9.3': ('6754a9ebc533bbba80050f50a292a52ef3eb7beb7804af7f84bdeaf0cf6f6cf2', 0x24d8, {
        'pxReadyTasksLists': 0x2000d304, 'xDelayedTaskList1': 0x2000d2f0, 'xDelayedTaskList2': 0x2000d2dc, 'xPendingReadyList': 0x2000d2c0, 'xSuspendedTaskList': 0x2000d294, 'pxCurrentTCB': 0x2000d390, 'last': 0x20007370, 'xTickCount': 0x2000d28c, 'uxCurrentNumberOfTasks': 0x2000d290, 'uxSchedulerSuspended': 0x2000d268, 'uxCriticalNesting': 0x20000a18, 'setup_mode': 0x20005028, 'wifi_up': 0x20005024, 'link_up': 0x20000e1c, 'status_mode': 0x20004ee4, 'dev_ip': 0x20008d28, 'dev_id': 0x20000974, 'heap_low': 0x20000e18, 'seen': 0x20000e20, 'crash': 0x480c0044, 'von': 0x1f0025a0, 'bis': 0x1f088a98, 'neu': 1}),
    '0.9.2': ('ed04692bf7c7d0b130410b343a3f7ed6fff6ecb29cd1fe25949a16753b54e239', 0x24d8, {
        'pxReadyTasksLists': 0x2000d1e0, 'xDelayedTaskList1': 0x2000d1cc, 'xDelayedTaskList2': 0x2000d1b8, 'xPendingReadyList': 0x2000d19c, 'xSuspendedTaskList': 0x2000d170, 'pxCurrentTCB': 0x2000d26c, 'last': 0x20007340, 'xTickCount': 0x2000d168, 'uxCurrentNumberOfTasks': 0x2000d16c, 'uxSchedulerSuspended': 0x2000d144, 'uxCriticalNesting': 0x200009e8, 'setup_mode': 0x20004ff8, 'wifi_up': 0x20004ff4, 'link_up': 0x20000dec, 'status_mode': 0x20004eb4, 'dev_ip': 0x20008c04, 'dev_id': 0x20000944, 'heap_low': 0x20000de8, 'seen': 0x20000df0, 'crash': 0x480c0044, 'von': 0x1f0025a0, 'bis': 0x1f086fc8, 'neu': 1}),
    '0.9.2 initial': ('cabc5fc9aab1ed4e2bef9e8bf84b37cd6965025e022023acf580c073e2ffb3c4', 0x23a8, {
        'pxReadyTasksLists': 0x20004e4c, 'xDelayedTaskList1': 0x20004e38, 'xDelayedTaskList2': 0x20004e24, 'xPendingReadyList': 0x20004e08, 'xSuspendedTaskList': 0x20004ddc, 'pxCurrentTCB': 0x20004ed8, 'last': 0x20002cec, 'xTickCount': 0x20004dd4, 'uxCurrentNumberOfTasks': 0x20004dd8, 'uxSchedulerSuspended': 0x20004db0, 'uxCriticalNesting': 0x200007d0, 'setup_mode': 0x20000bd4, 'wifi_up': 0x20000bd0, 'link_up': 0x20002d0c, 'status_mode': 0x20000c94, 'dev_ip': 0x20003280, 'dev_id': 0x2000072c, 'heap_low': 0x20002d08, 'seen': 0x20002d10, 'crash': 0x480c0044, 'von': 0x1f002470, 'bis': 0x1f062868, 'neu': 1}),
    '0.9.1': ('6d28b8183fb1fe38b440b984bb48881e3f8cdfc3c3c9f8a9e665ecca62054b2d', 0x24d8, {
        'pxReadyTasksLists': 0x2000d1e0, 'xDelayedTaskList1': 0x2000d1cc, 'xDelayedTaskList2': 0x2000d1b8, 'xPendingReadyList': 0x2000d19c, 'xSuspendedTaskList': 0x2000d170, 'pxCurrentTCB': 0x2000d26c, 'last': 0x20007340, 'xTickCount': 0x2000d168, 'uxCurrentNumberOfTasks': 0x2000d16c, 'uxSchedulerSuspended': 0x2000d144, 'uxCriticalNesting': 0x200009e8, 'setup_mode': 0x20004ff8, 'wifi_up': 0x20004ff4, 'link_up': 0x20000dec, 'status_mode': 0x20004eb4, 'dev_ip': 0x20008c04, 'dev_id': 0x20000944, 'heap_low': 0x20000de8, 'seen': 0x20000df0, 'crash': 0x480c0044, 'von': 0x1f0025a0, 'bis': 0x1f08bc08, 'neu': 1}),
    '0.9.1 initial': ('6a75caf902e86475ba868f5efbfc38c9bb026fefb2bbd6f081b1205d132b3892', 0x23a8, {
        'pxReadyTasksLists': 0x20004e4c, 'xDelayedTaskList1': 0x20004e38, 'xDelayedTaskList2': 0x20004e24, 'xPendingReadyList': 0x20004e08, 'xSuspendedTaskList': 0x20004ddc, 'pxCurrentTCB': 0x20004ed8, 'last': 0x20002cec, 'xTickCount': 0x20004dd4, 'uxCurrentNumberOfTasks': 0x20004dd8, 'uxSchedulerSuspended': 0x20004db0, 'uxCriticalNesting': 0x200007d0, 'setup_mode': 0x20000bd4, 'wifi_up': 0x20000bd0, 'link_up': 0x20002d0c, 'status_mode': 0x20000c94, 'dev_ip': 0x20003280, 'dev_id': 0x2000072c, 'heap_low': 0x20002d08, 'seen': 0x20002d10, 'crash': 0x480c0044, 'von': 0x1f002470, 'bis': 0x1f060308, 'neu': 1}),
    '0.9.0': ('8aaa43c5007ea31920a2004a0194d93b6921cf6d40fc378194b85e943ca4ef6c', 0x24d8, {
        'pxReadyTasksLists': 0x2000ce84, 'xDelayedTaskList1': 0x2000ce70, 'xDelayedTaskList2': 0x2000ce5c, 'xPendingReadyList': 0x2000ce40, 'xSuspendedTaskList': 0x2000ce14, 'pxCurrentTCB': 0x2000cf10, 'last': 0x20007230, 'xTickCount': 0x2000ce0c, 'uxCurrentNumberOfTasks': 0x2000ce10, 'uxSchedulerSuspended': 0x2000cde8, 'uxCriticalNesting': 0x200009e8, 'setup_mode': 0x20004fbc, 'wifi_up': 0x20004fb8, 'link_up': 0x20000dec, 'status_mode': 0x20004e78, 'dev_ip': 0x20008af4, 'dev_id': 0x20000944, 'heap_low': 0x20000de8, 'seen': 0x20000df0, 'crash': 0x480c0044, 'von': 0x1f0025a0, 'bis': 0x1f088ac8, 'neu': 1}),
    '0.9.0 initial': ('b424f3e4aa7c2632152f236b513561b5e35e43e705c96b2265fe10c235b4bef9', 0x23a8, {
        'pxReadyTasksLists': 0x20004e48, 'xDelayedTaskList1': 0x20004e34, 'xDelayedTaskList2': 0x20004e20, 'xPendingReadyList': 0x20004e04, 'xSuspendedTaskList': 0x20004dd8, 'pxCurrentTCB': 0x20004ed4, 'last': 0x20002ce8, 'xTickCount': 0x20004dd0, 'uxCurrentNumberOfTasks': 0x20004dd4, 'uxSchedulerSuspended': 0x20004dac, 'uxCriticalNesting': 0x200007d0, 'setup_mode': 0x20000bd4, 'wifi_up': 0x20000bd0, 'link_up': 0x20002d08, 'status_mode': 0x20000c90, 'dev_ip': 0x2000327c, 'dev_id': 0x2000072c, 'heap_low': 0x20002d04, 'seen': 0x20002d0c, 'crash': 0x480c0044, 'von': 0x1f002470, 'bis': 0x1f060138, 'neu': 1}),
    '0.8.2 oder 0.8.3': ('d5a8ff59b6180e6731476e2129ccf9d62a87d98d10058cbaa4ecb4e8ea6b9215', 0x24d8, {
        'pxReadyTasksLists': 0x2000cdb0, 'xDelayedTaskList1': 0x2000cd9c, 'xDelayedTaskList2': 0x2000cd88, 'xPendingReadyList': 0x2000cd6c, 'xSuspendedTaskList': 0x2000cd40, 'pxCurrentTCB': 0x2000ce3c, 'last': 0x2000722c, 'xTickCount': 0x2000cd38, 'uxCurrentNumberOfTasks': 0x2000cd3c, 'uxSchedulerSuspended': 0x2000cd14, 'uxCriticalNesting': 0x200009e8, 'setup_mode': 0x20004fbc, 'wifi_up': 0x20004fb8, 'link_up': 0x20000dec, 'status_mode': 0x20004e78, 'dev_ip': 0x20008a20, 'dev_id': 0x20000944, 'heap_low': 0x20000de8, 'seen': 0x20000df0, 'crash': 0x480c0044, 'von': 0x1f0025a0, 'bis': 0x1f087dd8, 'neu': 1}),
    '0.8.2 oder 0.8.3 initial': ('7f98eadcb2e6b8d3fed5df7e6bf02c63884263023a28db881fada884b6b4642c', 0x23a8, {
        'pxReadyTasksLists': 0x20004e44, 'xDelayedTaskList1': 0x20004e30, 'xDelayedTaskList2': 0x20004e1c, 'xPendingReadyList': 0x20004e00, 'xSuspendedTaskList': 0x20004dd4, 'pxCurrentTCB': 0x20004ed0, 'last': 0x20002ce4, 'xTickCount': 0x20004dcc, 'uxCurrentNumberOfTasks': 0x20004dd0, 'uxSchedulerSuspended': 0x20004da8, 'uxCriticalNesting': 0x200007d0, 'setup_mode': 0x20000bd4, 'wifi_up': 0x20000bd0, 'link_up': 0x20002d04, 'status_mode': 0x20000c90, 'dev_ip': 0x20003278, 'dev_id': 0x2000072c, 'heap_low': 0x20002d00, 'seen': 0x20002d08, 'crash': 0x480c0044, 'von': 0x1f002470, 'bis': 0x1f060018, 'neu': 1}),
    '0.8.1': ('8391e89bd14f5a98e15d1f0363570101331198604742d9d539cb7d69d84c3312', 0x24d8, {
        'pxReadyTasksLists': 0x2000cdc0, 'xDelayedTaskList1': 0x2000cdac, 'xDelayedTaskList2': 0x2000cd98, 'xPendingReadyList': 0x2000cd7c, 'xSuspendedTaskList': 0x2000cd50, 'pxCurrentTCB': 0x2000ce4c, 'last': 0x2000723c, 'xTickCount': 0x2000cd48, 'uxCurrentNumberOfTasks': 0x2000cd4c, 'uxSchedulerSuspended': 0x2000cd24, 'uxCriticalNesting': 0x200009e8, 'setup_mode': 0x20004fbc, 'wifi_up': 0x20004fb8, 'link_up': 0x20000dec, 'status_mode': 0x20004e78, 'dev_ip': 0x20008a30, 'dev_id': 0x20000944, 'heap_low': 0x20000de8, 'seen': 0x20000df0, 'crash': 0x480c0044, 'von': 0x1f0025a0, 'bis': 0x1f087e98, 'neu': 1}),
    '0.8.1 initial': ('71a7e97d90929c1d28901c9b64030353220fe5dd030193158255a4184788a3af', 0x23a8, {
        'pxReadyTasksLists': 0x20004e44, 'xDelayedTaskList1': 0x20004e30, 'xDelayedTaskList2': 0x20004e1c, 'xPendingReadyList': 0x20004e00, 'xSuspendedTaskList': 0x20004dd4, 'pxCurrentTCB': 0x20004ed0, 'last': 0x20002ce4, 'xTickCount': 0x20004dcc, 'uxCurrentNumberOfTasks': 0x20004dd0, 'uxSchedulerSuspended': 0x20004da8, 'uxCriticalNesting': 0x200007d0, 'setup_mode': 0x20000bd4, 'wifi_up': 0x20000bd0, 'link_up': 0x20002d04, 'status_mode': 0x20000c90, 'dev_ip': 0x20003278, 'dev_id': 0x2000072c, 'heap_low': 0x20002d00, 'seen': 0x20002d08, 'crash': 0x480c0044, 'von': 0x1f002470, 'bis': 0x1f05ff98, 'neu': 1}),
}
LIVE = [("ICSR", 0xE000ED04), ("CFSR", 0xE000ED28), ("HFSR", 0xE000ED2C), ("BFAR", 0xE000ED38)]
SAMPLES = 12


def u32(b, at):
    return struct.unpack_from("<I", b, at)[0]


class Mem:
    def __init__(self, ram, code):
        self.ram, self.code = ram, code

    def at(self, a, n):
        for base, b in ((RAM, self.ram), (CODE, self.code)):
            if base <= a and a + n <= base + len(b):
                return b[a - base:a - base + n]
        return None

    def w(self, a):
        b = self.at(a, 4)
        return u32(b, 0) if b else 0


def tasks(m, s):
    """(Name, Liste, Prioritaet, freier Stapel, PC, LR, Ruecksprungadressen)"""
    lists = [("bereit", s["pxReadyTasksLists"] + 20 * i) for i in range(7 if "neu" in s else 5)]
    lists += [("wartet auf Zeit", s["xDelayedTaskList1"]), ("wartet auf Zeit", s["xDelayedTaskList2"]),
              ("wird bereit", s["xPendingReadyList"]), ("wartet", s["xSuspendedTaskList"])]
    seen = set()
    for kind, l in lists:
        end = l + 8
        i = m.w(end + 4)
        for _ in range(40):
            if i == end or not m.at(i, 20):
                break
            # der Eintrag in xPendingReadyList haengt am zweiten Listenplatz der Aufgabe
            t = m.w(i + 12)
            i = m.w(i + 4)
            b = m.at(t, 76)
            if not b or t in seen:
                continue
            seen.add(t)
            name = bytes(c if 32 <= c < 127 else 63 for c in b[52:68].split(b"\0")[0]).decode()
            top, stack = u32(b, 0), u32(b, 48)
            free = 0
            while free < 20000 and m.at(stack + free, 1) == b"\xa5":
                free += 1
            now = " (laeuft gerade)" if t == m.w(s["pxCurrentTCB"]) else ""
            lr, pc = top + 52, top + 56
            if "neu" in s:      # hier liegt noch der Ruecksprung davor und vielleicht die FPU
                lr, pc = lr + 4, pc + 4
                if not m.w(top + 32) & 16:
                    lr, pc = lr + 64, pc + 64
            back = [m.w(top + 4 * k) for k in range(16, 400) if m.at(top + 4 * k, 4)]
            back = [x for x in back if x & 1 and s["von"] <= x < s["bis"]]
            yield name, kind + now, u32(b, 44), free, m.w(pc), m.w(lr), back[:14]


def ausgaben(nv):
    """die letzten Ausgaben der Firmware, auch wenn danach die andere Bank lief"""
    magic, pos = struct.unpack_from("<4sI", nv, LOG)
    if magic != b"LOG!" or pos > 2 * LOG_SIZE:
        return ""
    ring = nv[LOG + 8:LOG + 8 + LOG_SIZE]
    text = ring[:pos] if pos <= LOG_SIZE else ring[pos - LOG_SIZE:] + ring[:pos - LOG_SIZE]
    text = "".join(chr(c) if c == 10 or 32 <= c < 127 else "?" for c in text)
    return "\nLetzte Ausgaben der Firmware (Sekunden seit dem Start):\n%s\n" % text


def report(live, m, s, version, nv):
    out = ["Firmware %s" % version]
    out.append("vor dem Anhalten: " + ", ".join("%s %s" % (n, "?" if v is None else "%08x" % v) for n, v in live))
    out.append("Absturz-Merker: " + " ".join("%08x" % x for x in struct.unpack_from("<5I", nv, s["crash"] - NV if "neu" in s else 0x64)))
    out.append("voriger Start:  " + " ".join("%08x" % x for x in struct.unpack("<5I", m.at(s["last"], 20))))
    out.append("Zeit %d ms, Aufgaben %d, Planer gesperrt %d, kritisch %x" % tuple(
        m.w(s[n]) for n in ("xTickCount", "uxCurrentNumberOfTasks", "uxSchedulerSuspended", "uxCriticalNesting")))
    out.append("Einrichtung %d, WLAN %d/%d, Anzeige %d, IP %s, wenigster freier Speicher %d" % (
        m.w(s["setup_mode"]), m.w(s["wifi_up"]), m.w(s["link_up"]), m.w(s["status_mode"]),
        "ja" if m.w(s["dev_ip"]) else "nein", m.w(s["heap_low"])))
    if "neu" in s:
        text = [m.at(s[n], k).split(b"\0")[0].decode("ascii", "replace") for n, k in (("dev_ip", 16), ("dev_id", 8))]
        out.append("IP-Adresse %s, MAC endet auf %s" % (text[0] or "-", text[1]))
        out.append("zuletzt gemeldet " + " ".join(str(m.w(s["seen"] + 4 * i)) for i in range(4)))
        return out_tasks(out, m, s)
    ip, _, gw = (".".join(map(str, m.at(s["g_mlan"] + 4 * i, 4))) for i in (1, 2, 3))
    out.append("IP-Adresse %s, Router %s, MAC %s" % (ip, gw, ":".join("%02x" % c for c in m.at(s["wlan"] + 21, 6))))
    out.append("WLAN-Zustand %s, zuletzt gemeldet %s" % (
        m.at(s["wlan"] + 16, 4).hex(), " ".join(str(m.w(s["seen"] + 4 * i)) for i in range(4))))
    return out_tasks(out, m, s)


def out_tasks(out, m, s):
    for name, kind, prio, free, pc, lr, back in tasks(m, s):
        out.append("%-16s %s, Prioritaet %d, Stapel frei %d" % (name, kind, prio, free))
        out.append("    PC %08x LR %08x  %s" % (pc, lr, " ".join("%08x" % x for x in back)))
    return "\n".join(out) + "\n"


def main():
    os.chdir(os.path.dirname(os.path.abspath(__file__)))
    files = ["swd-tmp-live%d.bin" % i for i in range(len(LIVE) + SAMPLES)]
    names = {"ram": RAM_LEN, "code": CODE_LEN, "nv": NV_LEN}
    pre = swd_basis.PREAMBLE
    try:
        for f in files + ["swd-tmp-%s.bin" % n for n in names]:
            take(f, 0)
        # noch im laufenden Betrieb: wo steht der Prozessor? Das darf auch misslingen.
        cmds = ["catch {mww 0xE000EDFC 0x01000000}"]
        for f, a in zip(files, [a for _, a in LIVE] + [0xE000101C] * SAMPLES):
            cmds.append("catch {dump_image %s 0x%x 4}" % (f, a))
        cmds += ["reset halt", "dump_image swd-tmp-nv.bin 0x%x 0x%x" % (NV, NV_LEN),
                 "dump_image swd-tmp-ram.bin 0x%x 0x%x" % (RAM, RAM_LEN),
                 "dump_image swd-tmp-code.bin 0x%x 0x%x" % (CODE, CODE_LEN)]
        swd_basis.PREAMBLE = pre.replace("reset halt\nflash probe 0\n", "")
        print(">> Lese den Speicher des Chips, das kann eine Minute dauern ...", flush=True)
        ok = openocd(cmds)
        live = []
        for i, f in enumerate(files):
            b = take(f, 4)
            live.append((LIVE[i][0] if i < len(LIVE) else "PC", u32(b, 0) if b else None))
        got = {n: take("swd-tmp-%s.bin" % n, l) for n, l in names.items()}
        if not ok or None in got.values():
            raise Stop("Lesen fehlgeschlagen. Bitte Kabel und Strom pruefen.")
        for n, (sha, length, s) in BUILDS.items():
            if hashlib.sha256(got["code"][0x200:length]).hexdigest() == sha:
                text = report(live, Mem(got["ram"], got["code"]), s, n, got["nv"])
                break
        else:
            text = "Firmware unbekannt oder nicht gestartet, Kopf %s\n" % got["code"][:8].hex()
            text += "vor dem Anhalten: %s\n" % live
            text += "Absturz-Merker: %s\n" % got["nv"][0x40:0x78].hex()
        text += ausgaben(got["nv"])
        with open("diagnose.txt", "w") as f:
            f.write(text)
        print("\n" + text + "\nDer Chip steht jetzt still. Zum Weiterlaufen ST-Link abziehen und den Strom kurz trennen.")
        print("FERTIG: Das Ergebnis steht in diagnose.txt. Name und Passwort des WLAN stehen nicht darin, IP- und MAC-Adresse schon.")
        return 0
    finally:
        swd_basis.PREAMBLE = pre
        for f in files + ["swd-tmp-%s.bin" % n for n in names] + ["swd-tmp.cfg"]:
            if os.path.exists(f):
                os.remove(f)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Stop as e:
        print("\nABBRUCH: %s" % e)
        sys.exit(1)
