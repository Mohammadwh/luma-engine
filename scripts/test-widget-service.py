#!/usr/bin/env python3
"""Offline fixtures only. Never touch the actual inbox or send HTTP requests."""
import datetime as dt
import os
from pathlib import Path
import runpy
import tempfile
import unittest
from unittest.mock import patch

service = runpy.run_path(str(Path(__file__).with_name("luma-widget-service")))

class WidgetService(unittest.TestCase):
    def test_calendar(self):
        raw = b"""BEGIN:VCALENDAR
VERSION:2.0
PRODID:-//Luma//Calendar test//EN
BEGIN:VEVENT
UID:standup
SUMMARY:Daily
DTSTART:20260501T100000Z
RRULE:FREQ=DAILY;COUNT=5
EXDATE:20260503T100000Z
END:VEVENT
BEGIN:VEVENT
UID:standup
DTSTART:20260505T110000Z
RECURRENCE-ID:20260505T100000Z
SUMMARY:Rescheduled
END:VEVENT
BEGIN:VEVENT
UID:cancelled
SUMMARY:Cancelled
DTSTART:20260506T100000Z
STATUS:CANCELLED
END:VEVENT
BEGIN:VEVENT
UID:local
SUMMARY:Day off
DTSTART;VALUE=DATE:20260510
END:VEVENT
END:VCALENDAR
"""
        result = service["occurrences"](raw,dt.datetime(2026,5,2,9,tzinfo=dt.timezone.utc))
        self.assertEqual([e["title"] for e in result], ["Daily","Daily","Rescheduled","Day off"])
        self.assertTrue(result[-1]["allDay"])
        self.assertEqual(result[2]["at"],int(dt.datetime(2026,5,5,11,tzinfo=dt.timezone.utc).timestamp()*1000))

    def test_maildir(self):
        with tempfile.TemporaryDirectory() as home, patch.dict(os.environ, {"HOME":home}):
            folder = Path(home) / "Maildir/new"
            folder.mkdir(parents=True)
            (folder / "1").write_bytes(b"From: user@example.invalid\nSubject: Test\nContent-Type: text/html\n\n"
                b"<html><head><style>hidden</style></head><body>Summary<script>hidden</script>"
                b"<img src='https://example.invalid/pixel'></body></html>")
            (folder / "2").symlink_to("1")
            messages=service["mail"]({})["messages"]
            self.assertEqual(len(messages),1)
            self.assertEqual(messages[0]["subject"],"Test")
            self.assertEqual(messages[0]["body"],"Summary")

    def test_imap(self):
        with patch("imaplib.IMAP4_SSL") as connect:
            mailbox=connect.return_value.__enter__.return_value
            mailbox.select.return_value=("OK",[b"34"])
            mailbox.fetch.return_value=("OK",[(b"1",b"Subject: Example\r\n\r\nTest")])
            result=service["imap"]({"host":"mail.example.invalid","user":"test","password":"example"})
            mailbox.select.assert_called_once_with("INBOX",readonly=True)
            mailbox.fetch.assert_called_once_with("23:34","(BODY.PEEK[]<0.262144>)")
            self.assertEqual(result["messages"][0]["body"],"Test")

    def test_provider_input(self):
        with patch("urllib.request.build_opener") as http:
            for url in ("file:///tmp/example.ics","http://example.invalid","https://joe:pass@example.invalid",
                        "http://127.0.0.1:11434","data:text/plain,abc"):
                with self.assertRaises(service["UserError"]):
                    service["fetch"](url)
            http.assert_not_called()

    def test_llm(self):
        def reply(url,body,key,allow_loopback=False):
            self.assertTrue(allow_loopback)
            self.assertEqual(body["messages"],[{"role":"user","content":"Hello"}])
            self.assertNotIn("key",body)
            return b'{"choices":[{"message":{"content":"Reply"}}]}'
        with patch.dict(service["chat"].__globals__,fetch=reply):
            response=service["chat"]({"model":"test-model","endpoint":"http://127.0.0.1:11434",
                                      "history":[{"role":"user","content":"Hello"}]})
            self.assertEqual(response["text"],"Reply")

    def test_lyrics(self):
        def reply(url):
            self.assertIn("artist_name=A%26B",url)
            return b'{"syncedLyrics":"[00:02.12]Example"}'
        with patch.dict(service["lyrics"].__globals__,fetch=reply):
            result=service["lyrics"]({"title":"Test","artist":"A&B"})
            self.assertEqual(result["text"],"[00:02.12]Example")

if __name__ == "__main__":
    unittest.main()
