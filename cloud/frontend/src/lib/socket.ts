// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { io, type Socket } from 'socket.io-client';
import { API_URL } from './api.js';

/**
 * Single shared Socket.IO connection, authenticated by the Better-Auth
 * session cookie (`withCredentials`). The server puts it in the operator room.
 */
let socket: Socket | null = null;

export function getSocket(): Socket {
  if (socket) return socket;
  socket = io(API_URL || '/', {
    path: '/api/realtime',
    withCredentials: true,
    autoConnect: true,
    transports: ['websocket', 'polling'],
  });
  return socket;
}

export function closeSocket(): void {
  socket?.disconnect();
  socket = null;
}
