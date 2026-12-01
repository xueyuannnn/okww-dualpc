import re

from src.Labels import Labels
from src.task.BaseWWTask import BaseWWTask

FULL_BATCH_PATTERN = re.compile(r"(?<![\d.,/／])100\s*[/／]\s*100(?![\d.,/／])")
DISCARDED_ECHO_DIALOG = re.compile(r"(?=.*(?:[声聲]骸|\becho(?:es)?\b))(?=.*(?:[弃棄]置|\bdiscarded\b))", re.I)
MERGE_DIALOG_REMINDER = re.compile(r"(?:[数數][据據]|批量)\s*融合|\b(?:data|batch)\s+merge\b", re.I)
SMART_DISCARD = re.compile(r"智能[弃棄]置|\bsmart\s+discard\b", re.I)


class MergeEchoTask(BaseWWTask):

    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        self.name = "♻️ Merge Discarded Echoes"
        self.description = (
            "Merge discarded Echoes in batches of 100 when the game shows the Data Merge reminder."
        )
        self.notify_if_not_enough = True

    def run(self):
        self.ensure_main()
        hotkey = self.key_config.get("Bag Key", "b")
        self.send_key(hotkey)
        if not self.wait_until(
                lambda: not self.in_team_and_world(),
                time_out=5,
                raise_if_not_found=False,
        ):
            self.log_error(
                f"can not open bag with hotkey {hotkey}",
                notify=True,
            )
            return
        self.sleep(3)

        if dismiss := self._discard_merge_reminder():
            self.click(dismiss, after_sleep=2)
            self.sleep(2)
            self.click_relative(0.034, 0.293, after_sleep=1)
            self.click_relative(0.580, 0.911, after_sleep=4)
        else:
            if self.notify_if_not_enough:
                self.log_error(
                    "Could not confirm the Data Merge prompt for discarded Echoes",
                    notify=True,
                )
            self.ensure_main()
            return

        self.merge_echoes()

    def has_discard_merge_dialog(self):
        return self._discard_merge_reminder() is not None

    def _discard_merge_reminder(self):
        button = self.find_one([
            Labels.cancel_button_hcenter_vcenter,
            Labels.cancel_button_highlight_hcenter_vcenter,
        ])
        if not button:
            return None
        x, y = button.center()
        if x >= self.width * .5:
            return None
        body_bottom = min(.59, y / self.height - .035)
        body = ' '.join(line.name for line in self.ocr(.25, .28, .75, body_bottom))
        if (not SMART_DISCARD.search(body) and DISCARDED_ECHO_DIALOG.match(body)
                and MERGE_DIALOG_REMINDER.search(body)):
            return button
        return None

    def merge_echoes(self):
        self.open_merge_page()
        while self.merge_full_batch():
            pass

        self.ensure_main()

    def open_merge_page(self):
        self.click_relative(0.602, 0.124, after_sleep=0.5, hcenter=True)
        self.click_relative(0.520, 0.904, after_sleep=2, hcenter=True)
        self.click_relative(0.041, 0.918, after_sleep=1)
        self.click_relative(0.826, 0.840, after_sleep=0.5)
        self.click_relative(0.717, 0.204, after_sleep=0.5)
        self.click_relative(0.041, 0.918, after_sleep=0.5)

    def merge_full_batch(self):
        self.click_relative(0.310, 0.915, after_sleep=0.5)
        self.wait_click_feature(Labels.echo_select_all, horizontal_variance=0.3, after_sleep=1)
        full_batch = self.ocr(
            0.670,
            0.660,
            0.895,
            0.958,
            match=FULL_BATCH_PATTERN,
        )
        if not full_batch:
            self.log_info("All full batches of discarded Echoes have been merged.")
            return False

        self.click_relative(0.782, 0.910)
        self.wait_click_skip_dialog_confirm()
        self.sleep(3)
        self.click_relative(0.496, 0.972, after_sleep=1, hcenter=True)
        return True
