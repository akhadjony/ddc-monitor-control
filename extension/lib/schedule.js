// Day / night schedule for automatic mode switching. Pure module.

export const DEFAULT_SCHEDULE = { dayStart: '07:00', nightStart: '19:00' };

/** "07:30" -> 450 (minutes after midnight), or null if invalid. */
export function parseTime(text) {
  const m = /^(\d{1,2}):(\d{2})$/.exec(String(text ?? '').trim());
  if (!m) return null;
  const h = Number(m[1]);
  const min = Number(m[2]);
  if (h > 23 || min > 59) return null;
  return h * 60 + min;
}

function bounds(schedule = {}) {
  return {
    day: parseTime(schedule.dayStart) ?? parseTime(DEFAULT_SCHEDULE.dayStart),
    night: parseTime(schedule.nightStart) ?? parseTime(DEFAULT_SCHEDULE.nightStart),
  };
}

/** 'day' or 'night' for the given local time. Handles windows that wrap past midnight. */
export function periodAt(date, schedule) {
  const { day, night } = bounds(schedule);
  const now = date.getHours() * 60 + date.getMinutes();
  if (day === night) return 'day';
  if (day < night) return now >= day && now < night ? 'day' : 'night';
  return now >= day || now < night ? 'day' : 'night';
}

/** The next moment the period changes, as a Date. */
export function nextChange(date, schedule) {
  const { day, night } = bounds(schedule);
  const current = periodAt(date, schedule);
  const target = current === 'day' ? night : day;
  const next = new Date(date);
  next.setSeconds(0, 0);
  next.setHours(Math.floor(target / 60), target % 60);
  if (next <= date) next.setDate(next.getDate() + 1);
  return next;
}
