import re

from ok import TriggerTask, Logger
from src.task.SkipBaseTask import SkipBaseTask

logger = Logger.get_logger(__name__)


class AutoDialogTask(TriggerTask, SkipBaseTask):

    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        self.default_config = {'_enabled': True}
        self.skip = None
        self.trigger_interval = 0.5
        self.name = "⏭️ Skip Dialog during Quests"

    def run(self):
        if self.scene.in_team(self.in_team_and_world):
            return
        if self.check_skip():
            return
        if self.skip_message():
            return

    def skip_message(self):
        if self.find_one('message', horizontal_variance=0.15):
            if message_dialog := self.find_one('message_dialog', vertical_variance=0.4, horizontal_variance=0.2):
                click = message_dialog.copy(y_offset=2.5 * message_dialog.height)
                click.width = self.width_of_screen(0.47)
                self.click(click, after_sleep=0.2)
                self.log_info(f'click {click}')
                return True

        if not self.ocr(0.15, 0.033, 0.22, 0.085, match=re.compile(r'^(?:飞讯|飛訊)$')):
            return False
        pending = self.ocr(0.34, 0.26, 0.45, 0.83, match=re.compile(r'^(?:待发送|待發送)$'))
        if not pending:
            return False
        label = pending[0]
        self.click(label.x + self.width_of_screen(0.21), label.y + label.height * 2.25, after_sleep=0.35)
        return True
