// Copyright 2027 Z Emu Project
// Licensed under GPLv2 or any later version
// Refer to the LICENSE.txt file included.

/** Removes what could break the lists in which the text is shown. */
export function cleanText(text, maxLength) {
  if (typeof text !== "string") {
    return "";
  }
  return text
    .normalize("NFC")
    .replace(/[\p{Cc}\p{Cf}|]+/gu, " ")
    .trim()
    .slice(0, maxLength);
}

/** JSON numbers are only exact up to 53 bits, which is enough for the games of the 3DS. */
export function cleanGameId(id) {
  return Number.isSafeInteger(id) && id > 0 ? id : 0;
}
